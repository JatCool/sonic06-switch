# inclusive/leaf shares of samples whose stack contains a root function (stacks are at most 14 frames deep)
use strict; my($elf,$bin,$root,$max)=@ARGV; my(@a,@n); open my $n,'-|','C:/devkitPro/devkitA64/bin/aarch64-none-elf-nm.exe','-nC','--defined-only',$elf;
while(<$n>){if(/^([0-9a-f]+) [tTwW] (.+?)\r?$/){my($a,$s)=(hex $1,$2);push @a,$a;push @n,$s}}
my %m; sub sym{my $x=shift;$m{$x}//=do{my($l,$h)=(0,$#a);while($l<$h){my $m=($l+$h+1)>>1;$a[$m]<=$x?($l=$m):($h=$m-1)}my $s=$n[$l];$s=~s/\(PPCContext&.*//;$s=~s/^__imp__//;substr($s,0,44)}}
open my $f,'<:raw',$bin;local $/;my $d=<$f>;my(%i,%l,%p,$N,%u);
for(my $p=0;$p+68<=length $d;$p+=68){my($s,$t,$pc,@f)=unpack'V17',substr$d,$p,68;
 my @st=(sym($pc),map{sym($_-4)}grep{$_}@f);my @c;for(@st){push @c,$_ if !@c||$c[-1]ne$_}
 my $ok= $root eq 'main' ? $t==4294967295 && $c[0]!~/^svc/ : grep{$_ eq $root}@c; next unless $ok;$N++;$l{$c[0]}++;my%s;$i{$_}++ for grep{!$s{$_}++}@c;$p{join' < ',@c[0..($#c<8?$#c:8)]}++;$u{$s}=1}
printf "%s: %d samples in %d sample points\n",$root,$N,scalar keys%u; exit unless $N;
my $k=0;print "-- inclusive\n";for(sort{$i{$b}<=>$i{$a}}keys%i){last if $k++>=$max;printf "%5.1f %s\n",100*$i{$_}/$N,$_}
$k=0;print "-- leaf\n";for(sort{$l{$b}<=>$l{$a}}keys%l){last if $k++>=$max;printf "%5.1f %s\n",100*$l{$_}/$N,$_}
$k=0;print "-- stacks\n";for(sort{$p{$b}<=>$p{$a}}keys%p){last if $k++>=8;printf "%d %s\n",$p{$_},$_}
