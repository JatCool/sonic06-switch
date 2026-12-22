# self samples of a walker by call path (function+return offset), consecutive repeats of one function merged
use strict; my($elf,$bin,$fn,$inc)=@ARGV; my(@a,@n); open my $n,'-|','C:/devkitPro/devkitA64/bin/aarch64-none-elf-nm.exe','-nC','--defined-only',$elf;
while(<$n>){if(/^([0-9a-f]+) [tTwW] (.+?)\r?$/){push @a,hex $1;push @n,$2}}
sub sym{my $x=shift;my($l,$h)=(0,$#a);while($l<$h){my $m=($l+$h+1)>>1;$a[$m]<=$x?($l=$m):($h=$m-1)}my $s=$n[$l];$s=~s/\(PPCContext&.*//;$s=~s/^__imp__//;(substr($s,0,30),$x-$a[$l])}
open my $f,'<:raw',$bin;local $/;my $d=<$f>;my(%p,$N,$T);
for(my $p=0;$p+68<=length $d;$p+=68){my($s,$t,$pc,@f)=unpack'V17',substr$d,$p,68;next unless $t==4294967295;my($s0,$o0)=sym($pc);next if $s0=~/^svc/;$T++;next if !$inc&&$s0 ne $fn;
 my @c;for(map{[sym($_-4)]}grep{$_}@f){next if $_->[0] eq $s0&&!@c;if(@c&&$c[-1][0] eq $_->[0]){next}push @c,$_}
 $N++;$p{join' < ',map{sprintf'%s+%x',@$_}@c[0..($#c<5?$#c:5)]}++}
printf "%s %d of %d\n",$fn,$N,$T;my $k=0;for(sort{$p{$b}<=>$p{$a}}keys%p){last if $k++>9;print "  $p{$_} $_\n"}
