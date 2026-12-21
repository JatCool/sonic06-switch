use strict; my($bin)=@ARGV; open my $f,'<:raw',$bin;local $/;my $d=<$f>; my($elf)=$ARGV[1]; my(@a,@n); open my $n,'-|','C:/devkitPro/devkitA64/bin/aarch64-none-elf-nm.exe','-nC','--defined-only',$elf; {local $/="\n"; while(<$n>){if(/^([0-9a-f]+) [tTwW] (.+?)\r?$/){push @a,hex $1;push @n,$2}}}
sub sym{my $x=shift;my($l,$h)=(0,$#a);while($l<$h){my $m=($l+$h+1)>>1;$a[$m]<=$x?($l=$m):($h=$m-1)}$n[$l]}
my(%s,%b,$N);for(my $p=0;$p+68<=length $d;$p+=68){my($s,$t,$pc)=unpack'V3',substr$d,$p,68;$s{$s}=1;$b{$t}++ if sym($pc)!~/^svc(Wait|Sleep|Arbitrate)/}
$N=keys%s; my $o=0; for(sort{$b{$b}<=>$b{$a}}keys%b){printf "%-5s %.0f%%\n",$_==4294967295?'main':"t$_",100*$b{$_}/$N if $b{$_}>$N*.03; $o+=$b{$_}} printf "total %.0f%% of one core (3 cores = 300%%)\n",100*$o/$N;
