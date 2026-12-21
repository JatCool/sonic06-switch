# Maxwell hazards in a DKSH fragment/vertex shader, linear scan. perl chk.pl [-v] files
use strict; my $v=0; if($ARGV[0] eq'-v'){$v=1;shift@ARGV} my(%sum,$files);
for my $file(@ARGV){ open my $h,'<:raw',$file or die; local $/; my $d=<$h>; my $b=40; my($ctl,$csz,$off)=unpack('VVV',substr($d,$b+8,12)); my $st=$b+$ctl+0x80; my(@I);
 for(my $p=$st;$p+32<=length $d;$p+=32){ my $s=unpack('Q<',substr($d,$p,8)); push @I,[unpack('Q<',substr($d,$p+8+8*$_,8)),($s>>(21*$_))&0x1fffff] for 0..2 }
 $files++; my(%pw,%pr,%rdy,$cyc,$maxr); $cyc=0; my %hit;
 for my $n(0..$#I){ my($q,$c)=@{$I[$n]}; my $op=$q>>48; my($stl,$w,$r,$wt)=($c&15,($c>>5)&7,($c>>8)&7,($c>>11)&63);
  for my $k(0..5){ if($wt>>$k&1){ for my $x(keys%pr){ delete $pr{$x} if $pr{$x}[2]==$k } delete $pw{$_} for grep{$pw{$_}[0]==$k}keys%pw; delete $pr{$_} for grep{$pr{$_}[0]==$k}keys%pr } }
  my $hi=$op>>8; my($rd,$ra,$rb,$rc)=($q&255,($q>>8)&255,($q>>20)&255,($q>>39)&255); my(@s,@d); my $var=0;
  my $tex=($hi>=0xc0&&$hi<=0xc7)||($hi>=0xd8&&$hi<=0xdf); 
  if($hi==0xe0){$var=1;@s=(($q>>20)&255); push @s,$ra if $ra!=255; @d=($rd); push @s,$rc if $rc!=255}
  elsif($hi>=0xd8&&$hi<=0xdd||$hi==0xc0||$hi>=0xde&&$hi<=0xdf||$tex){$var=1; @s=($ra,$rb); if(($hi>=0xd8&&$hi<=0xd9)){@d=($rd,$rd+1,($q>>28)&255,(($q>>28)&255)+1)} elsif($op==0xdf50||$hi==0xdf){@d=($rd)} else{my $m=($q>>31)&15; my $i=0; @d=map{$rd+$i++}grep{$m>>$_&1}0..3; my $cnt=(($q>>28)&7)} }
  elsif(($op&0xfff8)==0xef90){$var=1;@s=($ra);@d=($rd);my $sz=($q>>48)&7;push @d,$rd+1 if $sz==5}
  elsif($hi==0xee||$hi==0xef){$var=1;@s=($ra);@d=($rd)}
  elsif(($op&0xfff8)==0x5080){$var=1;@s=($ra);@d=($rd)}
  elsif($hi==0x5c&&($op&0xff)>=0xa0&&($op&0xff)<0xc0||$hi==0x4c&&($op&0xff)>=0xa0&&($op&0xff)<0xc0){$var=1;@s=$hi==0x5c?($rb):();@d=($rd)}
  elsif($hi==0xe2||$hi==0xe3||$hi==0xf0||$hi==0x50&&($op&0xff)>=0xb0||$op==0||$hi==0x58&&($op&0xff)>=0x80||$hi==0x50&&($op&0xff)>=0x90){@s=();@d=()}
  else{ @s=($ra) unless $hi==0x01||($hi==0x5c||$hi==0x4c||$hi==0x38)&&($op&0xf8)==0x98||$hi==0x5c&&($op&0xff)==0x90; push @s,$rb if $hi>=0x58&&$hi<=0x5f||$hi==0x51; push @s,$rc if $hi==0x59||$hi==0x49||$hi==0x51||$hi==0x32||$hi==0x33||$hi==0x5b&&($op&0xff)<0x40||$hi==0x53; push @s,$rd if $hi==0x1e||$hi==0x0c||$hi>=0x0c&&$hi<=0x0f;
   @d=($rd) unless $hi==0x5b&&($op&0xff)>=0x60||$hi==0x4b&&($op&0xff)>=0x60||$hi==0x36||$hi==0x37||($hi==0x5b||$hi==0x4b)&&0 }
  @s=grep{$_<255}@s;@d=grep{$_<255}@d; $maxr=$_>$maxr?$_:$maxr for @d;
  for my $x(@s){ if($pw{$x}){$hit{'RAW var-latency result read without waiting'}++; print "$file #$n ".sprintf('%016x',$q)." reads r$x written by #$pw{$x}[1] (barrier $pw{$x}[0])\n" if $v} if(($rdy{$x}//0)>$cyc){$hit{'RAW fixed latency too short'}++; print "$file #$n ".sprintf('%016x',$q)." reads r$x ".($rdy{$x}-$cyc)." cycles early\n" if $v} }
  for my $x(@d){ if($pr{$x}&&$pr{$x}[1]!=$n){$hit{'WAR source of var-latency op overwritten'}++; print "$file #$n ".sprintf('%016x',$q)." overwrites r$x still read by #$pr{$x}[1] (barrier $pr{$x}[0])\n" if $v} if($pw{$x}){$hit{'WAW var-latency'}++; print "$file #$n ".sprintf('%016x',$q)." overwrites r$x pending from #$pw{$x}[1]\n" if $v} delete $pw{$x}; delete $rdy{$x} }
  if($var){ $pw{$_}=[$w,$n] for @d; $pr{$_}=[$r,$n,$w] for @s } else{ $rdy{$_}=$cyc+6 for @d }
  $cyc+=$stl; }
 $sum{$_}++ for keys%hit; my $g=unpack('V',substr($d,$b+$off+8,4)); $sum{'register beyond the declared count'}++,$v&&print "$file uses r$maxr of $g\n" if $maxr>=$g; }
print "$files shaders\n"; printf "%6d shaders: %s\n",$sum{$_},$_ for sort keys%sum;
