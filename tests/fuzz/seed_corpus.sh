#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 ]]; then
	echo "Usage: bash tests/fuzz/seed_corpus.sh CORPUS_DIR" >&2
	exit 1
fi

corpus=$1
fixture=tests/data/compat/1.5.0/dna_se_fastq.sp
mkdir -p "$corpus"/{fastq,tar,metadata,blocks,archive,seed}
cp tests/data/fixture_4.fastq tests/data/fixture_2.fasta "$corpus/fastq/"
cp "$fixture" "$corpus/tar/"
cp "$fixture" tests/data/compat/1.5.0/dna_se_fasta.sp \
	tests/data/compat/1.5.0/dna_pe_fastq.sp "$corpus/archive/"

long_name="$(printf 'x%.0s' {1..120})"
printf 'payload\n' >"$corpus/seed/$long_name"
tar --format=pax -cf "$corpus/tar/pax.tar" -C "$corpus/seed" "$long_name"
tar --format=gnu -cf "$corpus/tar/gnu.tar" -C "$corpus/seed" "$long_name"

tar -xOf "$fixture" cp.bin >"$corpus/metadata/cp.bin"
tar -xOf "$fixture" integrity.meta >"$corpus/metadata/integrity.meta"
printf '\001\000\000\004\000\000\000\000\000\000\000\000\000\000\000\001\002\001\001\001\002\000' \
	>"$corpus/metadata/text-format"
printf 'version=SPRING2_BUNDLE_V1\nread_archive=reads.sp\nr1_name=reads.fastq\n' \
	>"$corpus/metadata/bundle.meta"
cp "$corpus/metadata/bundle.meta" "$corpus/seed/bundle.meta"
cp "$fixture" "$corpus/seed/reads.sp"
tar -cf "$corpus/archive/bundle.tar" -C "$corpus/seed" bundle.meta reads.sp

tar -xOf "$fixture" id_1.0 >"$corpus/blocks/id"
python3 -c 'import pathlib, sys; lines = pathlib.Path(sys.argv[1]).read_text().splitlines(); sys.stdout.buffer.write(bytes(map(len, lines[1::4])))' \
	tests/data/fixture_4.fastq >"$corpus/blocks/quality"
tar -xOf "$fixture" quality_1.0 >>"$corpus/blocks/quality"
printf 'read-id\0' >"$corpus/blocks/packed-id"
printf '\001\000\144\000\000\000' >"$corpus/blocks/fasta-layout"
