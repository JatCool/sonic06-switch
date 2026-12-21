# per DKSH: clip distances declared (omap_sysvals_c) vs components actually stored (AST)
my %s; for my $f (@ARGV){ open my $h,'<:raw',$f or die; local $/; my $d=<$h>; my $b=40; # wrapper: magic,size,remap[32]
 my($ctl,$csz,$off)=unpack('VVV',substr($d,$b+8,12)); my($type,$ent)=unpack('VV',substr($d,$b+$off,8)); if($type!=0){next}
 my $sph=$b+$ctl+$ent-0; $sph=index($d,"hy did you make us waste space here")<0?$sph:$b+$ctl+0x30;
 my $decl=unpack('v',substr($d,$sph+0x48,2)); my $w=0;
 for(my $p=$sph+0x50;$p+32<=length $d;$p+=32){ for my $i(1..3){ my $q=unpack('Q<',substr($d,$p+8*$i,8)); next if ($q>>51)!=(0xeff0>>3); my $o=($q>>20)&0x3ff; my $n=(($q>>47)&3)+1; for(0..$n-1){my $a=$o+4*$_; $w|=1<<(($a-0x2c0)/4) if $a>=0x2c0&&$a<0x2e0}}}
 $s{sprintf "declared %04x written %02x",$decl,$w}++; } print "$_: $s{$_} vertex shaders\n" for sort keys %s;
