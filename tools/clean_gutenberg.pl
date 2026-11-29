#!/usr/bin/perl
# Cleans Project Gutenberg plain-text books into Markov training text:
# only the author's sentences, one paragraph per (wrapped) line.
# Usage: perl tools/clean_gutenberg.pl en|fr book1.txt book2.txt ... > data/author_clean.txt
use strict; use warnings; use utf8;
use Encode qw(decode);
binmode STDOUT, ':encoding(UTF-8)';

my $lang = shift @ARGV or die "usage: $0 en|fr files...\n";
die "language must be en or fr\n" unless $lang eq 'en' || $lang eq 'fr';

my $HEADING = qr/^(?:chapter|chap\.|book|stave|act|scene|part|volume|preface|contents|
    introduction|dedication|appendix|footnotes?|the\ end|finis|epilogue|prologue|
    livre|chapitre|tome|partie|scène|acte|personnages|première|deuxième|troisième|quatrième|cinquième|
    table|fin)\b/xi;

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
    local $/; my $text = <$fh>; close $fh;
    $text =~ s/\r//g; $text =~ s/^\x{FEFF}//;
    # keep only the book itself, without the Gutenberg license
    $text =~ s/\A.*?\*\*\*\s*START OF.*?\*\*\*[^\n]*\n//s;
    $text =~ s/\*\*\*\s*END OF.*\z//s;
    # editor's footnotes grouped at the end of the book
    $text =~ s/\n\s*(?:Notes \[from[^\n]*|NOTES|FOOTNOTES)\s*\n.*\z//s;
    # speaker lines in plays written as "- Valère -"; such plays put stage
    # directions in parentheses, which are dropped too
    my $dash_speakers = $text =~ s/^[ \t]*-[ \t]*[^\n-]{1,40}?[ \t]*-[ \t]*$//mg;
    $text =~ s/\([^()]*\)//g if $dash_speakers > 50;

    my @paras = split /\n\s*\n/, $text;
    # a play has many paragraphs that start with "NAME." -> strip those names
    my $speakers = grep { /^[A-Z][A-Z .'’-]{1,40}\.\s/ } @paras;
    my $is_play = $speakers > 50;
    if ($is_play) {
        # skip cast list / theatre programme: start at the "FIRST ACT" heading
        my ($first_act) = grep { $paras[$_] =~ /^\s*(?:FIRST ACT|ACT I\.?|ACT ONE)\s*$/ } 0 .. $#paras;
        splice @paras, 0, $first_act if defined $first_act;
    }

    my $in_cast = 0;
    for my $p (@paras) {
        my @lines = split /\n/, $p;
        next unless @lines;
        # cast list: skip the heading and the short-line paragraphs after it
        if ($p =~ /^\s*(?:THE )?(?:PERSONS|DRAMATIS|CHARACTERS)\b/i) { $in_cast = 1; next; }
        if ($in_cast) { if (grep { length >= 60 } @lines) { $in_cast = 0; } else { next; } }
        # tables: cast lists, contents with page numbers (column gaps of 4+ spaces)
        next if (grep { /\S {4,}\S/ } @lines) * 2 >= @lines && @lines > 0 && $p !~ /^\s*[A-Z][A-Z .'’-]+\.\s{1,3}\S/;
        $p = join ' ', map { s/^\s+|\s+$//gr } @lines;

        # normalize punctuation to plain ASCII so the same word always matches
        $p =~ tr/‘’‚′/''''/;
        $p =~ tr/“”„″/""""/;
        $p =~ s/…/.../g;
        $p =~ s/([\x{80}-\x{9F}])/decode('cp1252', chr(ord $1))/ge;  # mis-decoded cp1252 (oe)
        $p =~ s/\x{00A0}|\x{202F}|\x{2009}/ /g;              # non-breaking / thin spaces
        $p =~ s/\(_[^)]*_\)//g;                             # (_Aside_) style stage directions
        $p =~ s/\[[^\]]*\]//g;                              # [stage directions], [Illustration], [1]
        $p =~ s/_//g;                                       # _italics_
        $p =~ s/\{[^}]*\}//g;
        $p =~ s/(?:--|—|―|–)/ /g;                           # dashes glue words together
        if ($lang eq 'fr') {
            $p =~ s/[«»]//g;
            $p =~ s/\s+([;:!?])/$1/g;                       # "mot !" -> "mot!"
        }
        $p =~ s/^\s*[A-Z][A-Z .'-]{1,40}\.\s+// if $is_play;  # speaker name
        $p =~ s/\s+/ /g; $p =~ s/^ //; $p =~ s/ $//;

        next if $p eq '';
        next if $p !~ /\p{Ll}/;                             # no lowercase: headings, roman numerals
        next if $p =~ /gutenberg|https?:|www\.|transcri|illustrat|\S@\S|produced by|encoding:|^title:|rights of .* belong/i;
        next if $p =~ /etext|proofread|biblioth[eè]que nationale|gallica|exemplaires|droits r[eé]serv|polytonic|imprimerie|libraire|[eé]diteurs?\b/i;
        next if $p =~ /^source:|pages \d+-\d+|alias moli|dictionnaire des mots|\(\d{4}-\d{4}\)/i;
        next if $p =~ /^[IVXLC]+\.\s/ && split(' ', $p) <= 12;  # one contents entry: "I. Un camp Tartare."
        my @sentences = grep { /\S/ } split /[.!?]+/, $p;
        next if @sentences >= 5 && split(' ', $p) / @sentences < 3.5;  # lists: "Yvette. Boule de Suif. ..."
        my $upper = () = $p =~ /\p{Lu}/g;
        my $lower = () = $p =~ /\p{Ll}/g;
        next if $upper > $lower;                            # mostly capitals: titles, publisher blocks
        my $caps_words = () = $p =~ /\b\p{Lu}{2,}\b/g;
        next if $caps_words * 5 > split(' ', $p);           # many CAPS words: publisher ads
        if ($lang eq 'fr') {                                # English notes inside French books
            my $en = () = $p =~ /\b(?:the|and|of|is|this|that|with|we|are|have|for)\b/gi;
            my $fr = () = $p =~ /\b(?:le|la|les|et|de|des|un|une|est|que|il|dans)\b/gi;
            next if $en > $fr;
        }
        my $toc = () = $p =~ /\b(?:[IVXLC]+\.?|\d+\.|chapter|chapitre|livre|book)\s/gi;
        next if $toc >= 4;                                  # table of contents
        my @w = split ' ', $p;
        next if @w <= 12 && $p =~ $HEADING;                 # CHAPTER I. ..., LIVRE PREMIER ...
        next if @w <= 8 && $p !~ /[.?!]["')]*$/;            # title-page lines, captions
        next if $p =~ /^(?:by|par)\s/i && @w <= 8;          # "By Charles Dickens."
        print "$_\n" for wrap($p);
    }
}
