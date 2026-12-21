# count IPA instructions by sampling mode over fragment DKSH
my %c; for my $f (glob "out/build/switch-Release/MarathonRecompLib/dksh/dksh/*.dksh"){open my $h,"<:raw",$f;local $/;my $d=<$h>;my $b=40;my($ctl,$z,$off)=unpack("VVV",substr($d,$b+8,12));my($t)=unpack("V",substr($d,$b+$off,4));next if $t!=1;
 for(my $p=$b+$ctl+0x80;$p+32<=length $d;$p+=32){for my $i(1..3){my $q=unpack("Q<",substr($d,$p+8*$i,8));next unless ($q>>56)==0xe0; my $s=($q>>52)&3; my $m=($q>>54)&3; $c{"interp $m sample $s"}++}}}
print "$_: $c{$_}\n" for sort keys %c;
