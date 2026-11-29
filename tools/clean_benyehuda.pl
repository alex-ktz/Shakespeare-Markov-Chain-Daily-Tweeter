#!/usr/bin/perl
# Cleans Project Ben-Yehuda txt_stripped files (Hebrew) into Markov training text.
# Usage: perl -CSD tools/clean_benyehuda.pl raw/*.txt > data/author_clean.txt
use strict; use warnings; use utf8;
binmode STDOUT, ':encoding(UTF-8)';

sub wrap {    # lines <= ~200 chars so the C reader (fgets, 1000 bytes) never splits a word
    my ($text) = @_;
    my @out; my $line = '';
    for my $w (split ' ', $text) {
        if ($line ne '' && length($line) + 1 + length($w) > 200) { push @out, $line; $line = $w; }
        else { $line = $line eq '' ? $w : "$line $w"; }
    }
    push @out, $line if $line ne '';
    return @out;
}

for my $file (@ARGV) {
    open my $fh, '<:encoding(UTF-8)', $file or die "$file: $!";
    my @lines = <$fh>;
    close $fh;
    shift @lines;                                   # first line is the title
    for (@lines) {
        s/\r?\n$//;
        s/\x{FEFF}//g;
        next if /benyehuda\.org|×¤×¨×××§× ××.×××××/;   # credits footer
        next if /â©/;                               # footnote text
        next if /[A-Za-z]{3,}/;                    # image file names, URLs, foreign refs
        s/&nbsp;/ /g;
        s/&lt;&lt;.*?&gt;&gt;//g;                   # editor's <<corrections>>
        s/&lt;/</g; s/&gt;/>/g; s/&amp;/&/g;
        tr/„“”/"""/;                               # all double quotes as plain "
        s/[*#_]//g;
        next if /^[IVXLC]+\.\s/ && split(' ') <= 12;  # contents entries "II. ..."
        s{ / }{ }g;                               # rhymed-prose line separators
        s/…/.../g;                          # ellipsis character
        # niqqud / cantillation marks (keeps maqaf U+05BE, paseq, sof pasuq)
        s/[\x{0591}-\x{05BD}\x{05BF}\x{05C1}\x{05C2}\x{05C4}\x{05C5}\x{05C7}]//g;
        s/\[[^\]]*\]//g;                           # editor's notes / markers in [ ]
        s/(?<!\S)U(?=\s|–)|(?<!\S)[=+]\S*|\S*\d\+\S*//g;  # meter marks, grade marks
        s/\[\d+\]//g;                              # footnote markers [9]
        s/(?<=[\p{P}\p{L}])\d+(?=\s|$)//g;         # footnote digits glued to a word: ?4
        s/[\x{FE0E}\x{FE0F}\x{00AD}\x{200E}\x{200F}]//g;  # invisible marks
        s/(^|\s)[ââ-]+(?=\s|$)/$1/g;               # free-standing dashes
        s/\s+/ /g; s/^ //; s/ $//;
        next if $_ eq '';
        my @w = split ' ';
        next if @w <= 6 && !/[.?!:]["'×´]?$/;       # headings: short, no sentence end
        print "$_\n" for wrap($_);
    }
}
