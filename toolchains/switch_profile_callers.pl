# Who calls a hot function: perl switch_profile_callers.pl <ELF of the same build> profile.bin <name part> [thread; 4294967295 = main]
use strict; my($elf,$bin,$want,$th)=@ARGV; my(@a,@n); open my $n,'-|','C:/devkitPro/devkitA64/bin/aarch64-none-elf-nm.exe','-nC','--defined-only',$elf; while(<$n>){if(/^([0-9a-f]+) [tTwW] (.+?)\r?$/){push @a,hex $1;push @n,$2}}
sub sym{my $x=shift;return '?' if $x>$a[-1]+1e5;my($l,$h)=(0,$#a);while($l<$h){my $m=($l+$h+1)>>1;$a[$m]<=$x?($l=$m):($h=$m-1)}my $s=$n[$l];$s=~s/\(PPCContext&.*//;substr($s,0,60)}
open my $f,'<:raw',$bin;local $/;my $d=<$f>;my(%c,$t);for(my $p=0;$p+68<=length $d;$p+=68){my($s,$thr,$pc,@fr)=unpack'V17',substr$d,$p,68;next if defined $th&&$thr!=$th;$t++;next if index(sym($pc),$want)<0;$c{join' < ',map{sym($_-4)}grep{$_}@fr[0..7]}++}
my $i;for(sort{$c{$b}<=>$c{$a}}keys%c){last if $i++>7;printf"%4.1f%% %s\n",100*$c{$_}/$t,$_}
