# fragment DKSH: code size + gprs + count of texture ops
my @r; for my $f (glob "out/build/switch-Release/MarathonRecompLib/dksh/dksh/*.dksh"){ open my $h,'<:raw',$f; local $/; my $d=<$h>; my $b=40; my($ctl,$csz,$off)=unpack('VVV',substr($d,$b+8,12)); my($t,$e,$g)=unpack('VVV',substr($d,$b+$off,12)); next if $t!=1;
 my($n,$tex,$br,$cb)=(0)x4; my $st=$b+$ctl+0x80; for(my $p=$st;$p+32<=length $d;$p+=32){for my $i(1..3){my $q=unpack('Q<',substr($d,$p+8*$i,8));my $o=$q>>48;next if $o==0x50b0||$q==0;$n++;$tex++ if ($o&0xff00)==0xde00||($o&0xfc00)==0xc000||($o&0xff00)==0xdf00||($o&0xf800)==0xd800&&0;$br++ if ($o&0xfff0)==0xe240;$cb++ if ($o&0xfff8)==0xef90}}
 $f=~/([0-9A-F]{16})/; push @r,[$n,$g,$tex,$br,$cb,$1]}
@r=sort{$b->[0]<=>$a->[0]}@r; print scalar(@r)," frags\n"; print join("\t",qw(insn gprs tex bra ldc hash)),"\n"; print join("\t",@$_),"\n" for @r[0..14]; my $m=$r[@r/2]; print "median: @$m\n";
