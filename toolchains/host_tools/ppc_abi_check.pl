#!/usr/bin/perl
# ABI check before turning registers into locals: registers of a class that are live at a function's entry (value comes
# from the caller) or live right after a call (value comes from the callee). Run on code generated with everything in ctx.
# perl abi.pl ppc_recomp.N.cpp...
use strict; use warnings; no warnings 'portable';
my(%bit,@names); my $n=0;
for((map{"r$_"}0,2,11,12,14..31),(map{"f$_"}0,14..31),(map{"cr$_"}0..7),'ctr','xer'){$bit{$_}=[0,1<<$n];$names[0][$n++]=$_}
$n=0; for(map{"v$_"}14..31,32..63){$bit{$_}=[1,1<<$n];$names[1][$n++]=$_} $n=0; for(map{"v$_"}64..127){$bit{$_}=[2,1<<$n];$names[2][$n++]=$_}
my @vol=(0,0,0); for(qw(r0 r11 r12 f0 ctr xer cr0 cr1 cr5 cr6 cr7),map{"v$_"}32..63){$vol[$bit{$_}[0]]|=$bit{$_}[1]}
sub list{my @m=@_;my @o;for my $w(0..2){for(0..63){push @o,$names[$w][$_] if $names[$w][$_]&&($m[$w]>>$_)&1}}@o}
sub fn{ my($name,$L)=@_; my(@use,@def,@succ,%lab,@call,@t); my $c=0;
  for(@$L){ next if m{^\t//}||/^\s*$/; push @t,$_ }
  for my $i(0..$#t){ $lab{$1}=$i if $t[$i]=~/^(loc_\w+):/ }
  for my $i(0..$#t){ local $_=$t[$i]; my @u=(0,0,0); my @d=(0,0,0); my @s=($i+1); my $isCall=0;
    if(/^\s*(?:if \(.*\) )?goto (loc_\w+);/){ my $l=$1; my $cond=/^\s*if/||($i&&$t[$i-1]=~/^\s*(?:case|default)/); die "$name: no $l" unless defined $lab{$l}; @s=$cond?($i+1,$lab{$l}):($lab{$l}) }
    elsif(/^\s*return;/){@s=()} elsif(/__builtin_(unreachable|trap|debugtrap)/){@s=()}
    elsif(/^\tif .*\{\s*$/){ my $j=$i+1; $j++ while $j<$#t&&$t[$j]!~/^\t\}/; @s=($i+1,$j) }
    my $w; my $x=$_;
    if($x=~s/^\s*ctx\.((?:r|f|v|cr)\d+|ctr|xer)(?:\.\w+)?(?:\[\d+\])? = //){$w=$1}
    elsif($x=~s/^\s*simde_mm_store_\w+\((?:\(simde__m128i\*\))?ctx\.(v\d+)\.\w+, //){$w=$1}
    elsif($x=~s/^\s*ctx\.(cr\d)\.(?:compare|setFromMask)[^(]*\(//){$w=$1}
    if($w&&$bit{$w}){$d[$bit{$w}[0]]|=$bit{$w}[1]}
    if(/^\s*__(?:save|rest)\w+\(ctx, base\)/){ @d=@{[$d[0],$d[1],$d[2]]}; if(/__restgpr\w*_(\d+)/){$d[0]|=$bit{"r$_"}[1] for $1..31} elsif(/__restfpr\w*_(\d+)/){$d[0]|=$bit{"f$_"}[1] for $1..31} elsif(/__restvmx_(\d+)/){for($1..($1<32?31:127)){$d[$bit{"v$_"}[0]]|=$bit{"v$_"}[1]}} }
    elsif(/\(ctx, base\)/||/PPC_CALL_INDIRECT_FUNC/){$isCall=1; if(/ctx\.ctr/){$u[0]|=$bit{ctr}[1]} }
    elsif(/setjmp/){}
    else{ my $save= /^\s*PPC_STORE_U(?:64|32)\((?:ctx\.r1\.u32 \+ -?\d+|ea|ctx\.r(?:11|12)\.u32 \+ -?\d+), ctx\.([rf])(\d+)\.u\d+\);/ && $2>=14 ? "$1$2" : /^\s*simde_mm_store_si128\(\(simde__m128i\*\)\(base.*?\)ctx\.(v\d+)\.u8/ && substr($1,1)>=14 ? $1 : '';
      while($x=~/ctx\.((?:r|f|v|cr)\d+|ctr|xer)\b(\.\w+)?/g){my($r,$fl)=($1,$2//''); next unless $bit{$r}; next if $r eq'xer'&&$fl ne '.ca'; next if $r eq $save; $u[$bit{$r}[0]]|=$bit{$r}[1]}
      if($x=~/^\s*\w+\((?:ctx\.\w+(?:, )?)+\)/&&$x!~/PPC_STORE/){ } }
    push @use,\@u;push @def,\@d;push @succ,[grep{$_<=$#t}@s];$call[$i]=$isCall }
  my @in=map{[0,0,0]}0..$#t; my $ch=1; my $it=0; my %after;
  while($ch&&$it++<200){$ch=0; for my $i(reverse 0..$#t){ my @o=(0,0,0); for my $s(@{$succ[$i]}){$o[$_]|=$in[$s][$_] for 0..2}
      if($call[$i]){ for(0..2){ $after{$i}[$_]=$o[$_]&$vol[$_]; $o[$_]&=~$vol[$_] } }
      for(0..2){my $v=$use[$i][$_]|($o[$_]&~$def[$i][$_]); if($v!=$in[$i][$_]){$in[$i][$_]=$v;$ch=1}} } }
  my @e=list(@{$in[0]}); print "ENTRY $name @e\n" if @e;
  for my $i(sort{$a<=>$b}keys%after){my @a=list(map{$_//0}@{$after{$i}}[0..2]); if(@a){(my $c=$t[$i])=~s/^\s+|\s+$//g; print "AFTER $name $c @a\n"}}
}
my $cnt=0;
for my $file(@ARGV){ open my $f,'<',$file or die; my($name,@L); while(<$f>){ s/\r$//; if(/^PPC_FUNC_IMPL\((\w+)\) \{/){$name=$1;@L=();next} if(/^\}/&&$name){fn($name,\@L);$cnt++;undef $name;next} push @L,$_ if $name } }
print STDERR "$cnt functions\n";
