#!/usr/bin/perl
# Decodes profile.bin (gpu/plume_deko3d.cpp, ProfilerMain) against the ELF of the same build.
# usage: perl switch_profile.pl MarathonRecomp.elf profile.bin [nm]
# Per thread: self time (where the pc is) and inclusive time (anywhere on the stack), in % of the samples.
use strict; use warnings;
my ($elf, $bin, $nm) = @ARGV;
$nm //= 'C:/devkitPro/devkitA64/bin/aarch64-none-elf-nm.exe';
my (@addr, @name);
open my $n, '-|', $nm, '-nC', '--defined-only', $elf or die "nm: $!";
while (<$n>) { if (/^([0-9a-f]+) [tTwW] (.+?)\r?$/) { push @addr, hex $1; push @name, $2 } }
die "no symbols in $elf" unless @addr;
my ($start) = grep { $name[$_] eq '_start' } 0..$#name;
my $base = defined $start ? $addr[$start] : 0;
sub sym { my $a = $_[0] + $base; return '?' if $a > $addr[-1] + 0x100000; my ($l, $h) = (0, $#addr);
    while ($l < $h) { my $m = ($l + $h + 1) >> 1; $addr[$m] <= $a ? ($l = $m) : ($h = $m - 1) } return substr $name[$l], 0, 110 }
open my $f, '<:raw', $bin or die "$bin: $!"; local $/; my $d = <$f>;
my (%total, %self, %incl);
for (my $p = 0; $p + 68 <= length $d; $p += 68) {
    my ($sample, $thread, $pc, @fr) = unpack 'V17', substr $d, $p, 68;
    $total{$thread}++; $self{$thread}{sym($pc)}++;
    my %seen; $seen{sym($pc)} = 1; $seen{sym($_ - 4)} = 1 for grep { $_ } @fr;
    $incl{$thread}{$_}++ for keys %seen;
}
for my $t (sort { $a <=> $b } keys %total) {
    my $label = $t == 0xFFFFFFFF ? 'main' : $t; print "\n=== thread $label ($total{$t} samples)\n";
    for (['self', \%self, 25], ['inclusive', \%incl, 45]) { my ($title, $h, $max) = @$_; print "-- $title\n"; my $i = 0;
        for my $s (sort { $h->{$t}{$b} <=> $h->{$t}{$a} } keys %{$h->{$t}}) { last if $i++ >= $max || $h->{$t}{$s} < $total{$t} / 200;
            printf "%5.1f%% %s\n", 100 * $h->{$t}{$s} / $total{$t}, $s } }
}
