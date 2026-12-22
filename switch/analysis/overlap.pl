# samples where one thread is inside a Havok call that changes the world while another thread is inside the Havok step
use strict; my($elf,@bins)=@ARGV; my(@a,@n); open my $n,'-|','C:/devkitPro/devkitA64/bin/aarch64-none-elf-nm.exe','-n','--defined-only',$elf;
while(<$n>){if(/^([0-9a-f]+) [tTwW] (\S+)/){push @a,hex $1;my $s=$2;$s=$1 if $s=~/(sub_[0-9A-F]{8})/;push @n,$s}}
my %m;sub sym{my $x=shift;$m{$x}//=do{my($l,$h)=(0,$#a);while($l<$h){my $m=($l+$h+1)>>1;$a[$m]<=$x?($l=$m):($h=$m-1)}$n[$l]}}
my %mut=map{("sub_$_"=>1)}qw(8282DF78 8282E230 8282E4D0 8282E5F8 82831D20 82832D98 82832F50 82833430 828344A0 82834628 82834B78 82834BF0 82834D98 82849FB0 8284A0D0 8284A790 8283FF78 828430C8 828418B0 8282E748 82843CF8 82841760 828415F0 82833088 828332A0 828336A8 82833730 828338E8 828338C8 82835388);
for my $b(@bins){next unless open my $f,'<:raw',$b;local $/;my $d=<$f>;my(%step,%mu,%all);
 for(my $p=0;$p+68<=length $d;$p+=68){my($s,$t,$pc,@f)=unpack'V17',substr$d,$p,68;$all{$s}=1;my @c;for(sym($pc),map{sym($_-4)}grep{$_}@f){push @c,$_ if !@c||$c[-1]ne$_}
  my $in=grep{$_ eq 'sub_8282DA50'||$_ eq 'sub_8286E310'}@c;if($in){$step{$s}=$t;next}
  for my $i(0..$#c){if($mut{$c[$i]}){push @{$mu{$s}},[$t,join' < ',@c[0..($#c<9?$#c:9)]];last}}}
 my($o,%h)=(0);for my $s(keys%mu){for my $x(@{$mu{$s}}){my $k=$step{$s}?'DURING STEP':'outside';$h{$k}++;$h{"$k: t$x->[0] $x->[1]"}++}}
 printf "%s: %d samples, %d in a step\n",$b,scalar keys%all,scalar keys%step;print "   $h{$_} $_\n" for(sort{$h{$b}<=>$h{$a}}keys%h)[0..11];}
