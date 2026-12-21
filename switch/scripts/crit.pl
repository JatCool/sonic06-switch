# Self time on guest threads: samples where main runs (main self) plus, when main waits for workers, every busy worker (weighted by its share of the 3 cores)
use strict; my($elf,$bin)=@ARGV; my(@a,@n); open my $n,'-|','C:/devkitPro/devkitA64/bin/aarch64-none-elf-nm.exe','-nC','--defined-only',$elf; while(<$n>){if(/^([0-9a-f]+) [tTwW] (.+?)\r?$/){push @a,hex $1;push @n,$2}}
my %m; sub sym{my $x=shift;$m{$x}//=do{my($l,$h)=(0,$#a);while($l<$h){my $m=($l+$h+1)>>1;$a[$m]<=$x?($l=$m):($h=$m-1)}my $s=$n[$l];$s=~s/\(PPCContext&.*//;substr($s,0,80)}}
open my $f,'<:raw',$bin;local $/;my $d=<$f>;my(%s,%m1,%w,$N,%tot);
for(my $p=0;$p+68<=length $d;$p+=68){my($s,$t,$pc)=unpack'V3',substr$d,$p,68;$s{$s}{$t}=sym($pc)}
for my $s(values%s){$N++;my $m=$s->{4294967295};my @b=grep{$_!=4294967295&&$s->{$_}!~/^svc(Wait|Sleep)/}keys%$s;$tot{$s->{$_}}++ for grep{$s->{$_}!~/^svc(Wait|Sleep)/}keys%$s;if($m!~/^svcWait/){$m1{$m}++;next}$w{$s->{$_}}+=1/@b for @b}
my %c;$c{$_}+=$m1{$_} for keys%m1;$c{$_}+=$w{$_} for keys%w;my $i;printf"%-60s crit%% main%% waitshare%% allthreads%%\n",'';for(sort{$c{$b}<=>$c{$a}}keys%c){last if $i++>34;printf"%-60.60s %5.1f %5.1f %5.1f %5.1f\n",$_,100*$c{$_}/$N,100*$m1{$_}/$N,100*$w{$_}/$N,100*$tot{$_}/$N}
