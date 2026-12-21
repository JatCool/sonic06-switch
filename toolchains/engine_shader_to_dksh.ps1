<#
 engine_shader_to_dksh.ps1 - engine (HLSL -> dxc SPIR-V) shader -> wrapped deko3d DKSH.
   spirv-cross (Vulkan GLSL 460) -> text post-pass (this file) -> uam -> DkshWrapperHeader + DKSH
 usage: engine_shader_to_dksh.ps1 -Spv x.spv -Out x.dksh -Stage vert|frag -SpirvCross <exe> -Uam <exe>

 Binding contract (MarathonRecomp/gpu/plume_deko3d_shader.h):
   UBO 0/1/2  VertexShaderConstants / PixelShaderConstants / SharedConstants. The engine shaders read them
              through PhysicalStorageBuffer pointers (g_PushConstants.<Field> + offset) under __spirv__; the post-pass
              rewrites those loads to uvec4 UBO reads (video.cpp binds the same data with setGraphicsRootDescriptor
              on Switch, so gamma_correction / movie / burnout blur / conditional survey work unchanged).
   UBO 4      the plain push constant struct (copy/resolve: ResourceDescriptorIndex, imgui: ImGuiPushConstants).
              Same byte offsets as the plume push constant range (all members are scalar/vec2, std140-safe).
   SSBO 0     RWStructuredBuffer (conditional survey).
   textures   bindless: sampler*(uvec2(image | sampler << 20, 0)); heap index == deko id.
#>
param([Parameter(Mandatory)][string]$Spv,[Parameter(Mandatory)][string]$Out,[Parameter(Mandatory)][string]$Stage,
      [Parameter(Mandatory)][string]$SpirvCross,[Parameter(Mandatory)][string]$Uam,[switch]$KeepGlsl)
$ErrorActionPreference='Stop'
Add-Type -TypeDefinition @'
using System; using System.Text; using System.Text.RegularExpressions; using System.Collections.Generic;
public static class EnginePost {
  static int Close(string s,int open,char o,char c){int d=0;for(int i=open;i<s.Length;i++){if(s[i]==o)d++;else if(s[i]==c){d--;if(d==0)return i;}}throw new Exception("unbalanced");}
  static List<string> Args(string s){var r=new List<string>();int d=0,st=0;for(int i=0;i<s.Length;i++){char ch=s[i];if(ch=='('||ch=='[')d++;else if(ch==')'||ch==']')d--;else if(ch==','&&d==0){r.Add(s.Substring(st,i-st).Trim());st=i+1;}}r.Add(s.Substring(st).Trim());return r;}
  // field -> (binding, short name, vec4 count)
  static readonly Dictionary<string,object[]> Fields=new Dictionary<string,object[]>{
    {"VertexShaderConstants",new object[]{0,"vs",256}},{"PixelShaderConstants",new object[]{1,"ps",224}},{"SharedConstants",new object[]{2,"sh",20}}};
  static string Body(string t,string sh){
    string w="cm_"+sh+"[a>>4u][(a>>2u)&3u]";
    switch(t){
      case "uint": return "return "+w+";";
      case "int": return "return int("+w+");";
      case "bool": return "return "+w+"!=0u;";
      case "float": return "return uintBitsToFloat("+w+");";
      case "vec4": return "return uintBitsToFloat(cm_"+sh+"[a>>4u]);";
      case "vec2": return "uvec4 v=cm_"+sh+"[a>>4u]; return uintBitsToFloat(((a&8u)!=0u)? v.zw : v.xy);";
      case "ivec2": return "uvec4 v=cm_"+sh+"[a>>4u]; return ivec2(((a&8u)!=0u)? v.zw : v.xy);";
    }
    throw new Exception("unsupported pointer type "+t);
  }
  public static string Run(string g, bool isFrag, List<int> locs){
    var used=new SortedSet<string>(); var fns=new SortedSet<string>();
    var pc=Regex.Match(g,@"layout\(push_constant[^)]*\)\s*uniform\s+\w+\s*\{[^}]*\}\s*(\w+);");
    if(pc.Success){
      if(!pc.Value.Contains("uint64_t")) g=g.Replace(pc.Value,pc.Value.Replace("push_constant, std430","std140, binding = 4")); // plain push struct -> UBO 4
      else {
        g=g.Replace(pc.Value,"");
        string n=pc.Groups[1].Value;
        string addr=@"\w+Pointer\("+n+@"\.(\w+)(?:\s*\+\s*(\d+)ul)?\)";
        var vars=new Dictionary<string,string[]>();
        // pointer variable: "vec4Pointer _71 = vec4Pointer(pc.Field + Nul);" -> "uint _71 = Nu;"
        g=Regex.Replace(g,@"\b(\w+)Pointer\s+(_\d+)\s*=\s*"+addr,m=>{vars[m.Groups[2].Value]=new[]{m.Groups[1].Value,m.Groups[3].Value};used.Add(m.Groups[3].Value);return "uint "+m.Groups[2].Value+" = "+(m.Groups[4].Success?m.Groups[4].Value:"0")+"u";});
        foreach(var kv in vars) g=Regex.Replace(g,@"\b"+kv.Key+@"\.value\b",m=>{string t=kv.Value[0],f=(string)kv.Value[1];fns.Add(t+" "+f);return "ld_"+t+"_"+Fields[f][1]+"("+kv.Key+")";});
        // direct "typePointer(pc.Field + Nul).value"
        g=Regex.Replace(g,@"\b(\w+)Pointer\("+n+@"\.(\w+)(?:\s*\+\s*(\d+)ul)?\)\.value",m=>{string t=m.Groups[1].Value,f=m.Groups[2].Value;fns.Add(t+" "+f);used.Add(f);return "ld_"+t+"_"+Fields[f][1]+"("+(m.Groups[3].Success?m.Groups[3].Value:"0")+"u)";});
        if(Regex.IsMatch(g,@"\w+Pointer\(")) throw new Exception("unhandled pointer use");
        if(g.Contains(n+".")) throw new Exception("unhandled push constant use");
      }
    }
    g=Regex.Replace(g,@"layout\(buffer_reference\)\s*buffer\s+\w+;\r?\n","");
    g=Regex.Replace(g,@"layout\(buffer_reference[^)]*\)\s*buffer\s+\w+\s*\{[^}]*\};\r?\n","");
    g=g.Replace("nonuniformEXT(","(");
    // texture heaps -> bindless handles
    var heaps=new Dictionary<string,string>();
    foreach(Match m in Regex.Matches(g,@"layout\([^)]*\)\s*uniform\s+(texture2DArray|texture2DMS|texture2D|textureCube|sampler)\s+(\w+)\[\];\r?\n")){
      string t=m.Groups[1].Value,n=m.Groups[2].Value;
      if(t!="sampler") heaps[n]= t=="texture2D"?"sampler2D":t=="texture2DArray"?"sampler2DArray":t=="texture2DMS"?"sampler2DMS":"samplerCube";
      g=g.Replace(m.Value,"");}
    var sb=new StringBuilder(); int p=0;
    var rc=new Regex(@"\b(sampler2DArray|sampler2DMS|sampler2D|samplerCube)\((\w+)\[");
    while(true){var m=rc.Match(g,p); if(!m.Success){sb.Append(g,p,g.Length-p);break;}
      if(!heaps.ContainsKey(m.Groups[2].Value)){sb.Append(g,p,m.Index+m.Length-p);p=m.Index+m.Length;continue;}
      int open=g.IndexOf('(',m.Index); int close=Close(g,open,'(',')');
      var a=Args(g.Substring(open+1,close-open-1));
      string t=a[0].Substring(a[0].IndexOf('[')+1); t=t.Substring(0,t.LastIndexOf(']'));
      string s=a[1].Substring(a[1].IndexOf('[')+1); s=s.Substring(0,s.LastIndexOf(']'));
      sb.Append(g,p,m.Index-p); sb.Append(m.Groups[1].Value+"(uvec2(("+t+") | (("+s+") << 20u), 0u))"); p=close+1;}
    g=sb.ToString();
    foreach(var h in heaps){ var rb=new Regex(@"\b"+h.Key+@"\[");   // bare heap[T] (texelFetch/textureSize): sampler id 0
      sb=new StringBuilder(); p=0;
      while(true){var m=rb.Match(g,p); if(!m.Success){sb.Append(g,p,g.Length-p);break;}
        int open=m.Index+m.Length-1; int close=Close(g,open,'[',']');
        sb.Append(g,p,m.Index-p); sb.Append(h.Value+"(uvec2(("+g.Substring(open+1,close-open-1)+"), 0u))"); p=close+1;}
      g=sb.ToString(); }
    if(Regex.IsMatch(g,@"uniform\s+(texture\w*|sampler\w*)\s+\w+\[\]")) throw new Exception("unhandled unsized array");
    g=Regex.Replace(g,@"#if defined\(GL_ARB_gpu_shader_int64\)[\s\S]*?#endif\r?\n","");
    g=Regex.Replace(g,@"spirv_instruction\([^\n]*\n","").Replace("spvNMax(","max(").Replace("spvNMin(","min(").Replace("gl_VertexIndex","gl_VertexID").Replace("gl_InstanceIndex","gl_InstanceID");
    g=Regex.Replace(g,@"^#extension .*\r?\n","",RegexOptions.Multiline);
    g=Regex.Replace(g,@"set\s*=\s*\d+\s*,\s*","");
    g=Regex.Replace(g,@"^#version 460\r?\n","",RegexOptions.Multiline);
    if(!isFrag){ var set=new SortedSet<int>(); foreach(Match m in Regex.Matches(g,@"layout\(location = (\d+)\) in ")) set.Add(int.Parse(m.Groups[1].Value));
      var map=new Dictionary<int,int>(); int k=0; foreach(var l in set){map[l]=k++;locs.Add(l);}
      g=Regex.Replace(g,@"layout\(location = (\d+)\) in ",m=>"layout(location = "+map[int.Parse(m.Groups[1].Value)]+") in "); }
    var pre=new StringBuilder("#version 460\n#extension GL_ARB_bindless_texture : require\n");
    foreach(var f in used){var fi=Fields[f]; pre.Append("layout(std140, binding = "+fi[0]+") uniform Ubo_"+fi[1]+" { uvec4 cm_"+fi[1]+"["+fi[2]+"]; };\n");}
    foreach(var e in fns){var s=e.Split(' ');string t=s[0],f=s[1];string sh=(string)Fields[f][1];
      pre.Append(t+" ld_"+t+"_"+sh+"(uint a){ "+Body(t,sh)+" }\n");}
    return pre+g;
  }
}
'@
$ErrorActionPreference='Continue'; $vk=& $SpirvCross $Spv --version 460 --vulkan-semantics --flip-vert-y 2>&1; $rc=$LASTEXITCODE; $ErrorActionPreference='Stop'
if($rc){throw "spirv-cross: $vk"}
$g=($vk -join "`n")+"`n"
$locs=New-Object 'System.Collections.Generic.List[int]'
$g=[EnginePost]::Run($g,$Stage -eq 'frag',$locs)
$glsl=[IO.Path]::ChangeExtension($Out,"$Stage.glsl")
[IO.File]::WriteAllText($glsl,$g)
$raw="$Out.raw"
$ErrorActionPreference='Continue'; $r=(& $Uam -s $Stage -o $raw $glsl 2>&1 | Out-String); $uamRc=$LASTEXITCODE; $ErrorActionPreference='Stop'
if($uamRc -ne 0 -or -not (Test-Path $raw)){ throw "uam failed for $glsl`n$r" }
# DkshWrapperHeader { u32 'MRDK'; u32 dkshSize; u8 vertexInputRemap[32] } + DKSH (remap: guest location -> compacted deko location)
$dksh=[IO.File]::ReadAllBytes($raw)
$hdr=New-Object byte[] 40
[BitConverter]::GetBytes([uint32]0x4B44524D).CopyTo($hdr,0)
[BitConverter]::GetBytes([uint32]$dksh.Length).CopyTo($hdr,4)
for($i=8;$i -lt 40;$i++){$hdr[$i]=0xFF}
for($i=0;$i -lt $locs.Count;$i++){ if($locs[$i] -ge 32){throw "vertex location >= 32"}; $hdr[8+$locs[$i]]=[byte]$i }
[IO.File]::WriteAllBytes($Out,[byte[]]($hdr+$dksh))
Remove-Item $raw
if(-not $KeepGlsl){ Remove-Item $glsl }
