#!/usr/bin/perl
# Prints an ld --section-ordering-file that puts the ~500 hottest functions first in .text.
# usage (bash; PowerShell's > writes UTF-16): perl section_order.pl <elf of the same build> <profile.bin|hitches.bin>... > order.ld
use strict; use warnings;
my ($elf, @bins) = @ARGV;
die "usage: $0 elf profile.bin...\n" unless @bins;
my $nm = 'C:/devkitPro/devkitA64/bin/aarch64-none-elf-nm.exe';
my (@addr, @names); # one entry per address, with every alias: only one of them names the section
open my $n, '-|', $nm, '-n', '--defined-only', $elf or die "nm: $!";
while (<$n>) {
    next unless /^([0-9a-f]+) [tTwW] (\S+?)\r?$/;
    my $a = hex $1;
    push @addr, $a and push @names, [] unless @addr && $addr[-1] == $a;
    push @{ $names[-1] }, $2;
}
close $n or die "nm failed on $elf\n";
die "no symbols in $elf\n" unless @addr;

my (%hits, $used, $svc, $outside);
$used = $svc = $outside = 0;
for my $bin (@bins) {
    open my $f, '<:raw', $bin or die "$bin: $!\n"; local $/; my $d = <$f>;
    for (my $p = 0; $p + 68 <= length $d; $p += 68) {
        my $pc = unpack 'x8 V', substr $d, $p, 68; # pc is relative to _start, which is at 0
        if ($pc < $addr[0] || $pc > $addr[-1] + 0x1000) { $outside++; next }
        my ($l, $h) = (0, $#addr);
        while ($l < $h) { my $m = ($l + $h + 1) >> 1; $addr[$m] <= $pc ? ($l = $m) : ($h = $m - 1) }
        if (grep { /^svc[A-Z]/ } @{ $names[$l] }) { $svc++; next } # blocked in the kernel, not running
        $hits{$l}++; $used++;
    }
}
die "no samples inside the module\n" unless $used;
# Idle threads sit in svc stubs, so they dominate every real profile unless the ELF is from another build.
die "only $svc of $used+$svc samples in svc stubs: not the ELF of this profile?\n" if $svc < $used;

my @hot = sort { $hits{$b} <=> $hits{$a} || $a <=> $b } keys %hits;
my $all = @hot;
splice @hot, 500 if @hot > 500;
my $covered = 0; $covered += $hits{$_} for @hot;
printf STDERR "samples: %d used, %d in svc, %d outside; %d functions, top %d cover %.1f%%\n",
    $used, $svc, $outside, $all, scalar @hot, 100 * $covered / $used;

binmode STDOUT;
# The ordering file is applied before the linker script, so without this line crt0 (the NRO entry) gets pushed off address 0.
print ".text : {\nKEEP(*(.crt0))\n";
for my $i (@hot) {
    my @s;
    for (@{ $names[$i] }) {
        push @s, /^(.+?)\.cold(\.\d+)?$/ ? (".text.unlikely.$1", ".text.unlikely.$_") : (".text.$_", ".text.hot.$_", ".text.startup.$_");
    }
    printf "*(%s) /* %d */\n", "@s", $hits{$i};
}
print "}\n";
