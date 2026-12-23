#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
	echo "Usage: bash tests/fuzz/seed_corpus.sh CORPUS_DIR [SPRING2_EXECUTABLE]" >&2
	exit 1
fi

corpus=$1
spring2=${2:-${SPRING2_EXECUTABLE:-}}
fixture=tests/data/compat/1.5.0/dna_se_fastq.sp
mkdir -p "$corpus"/{fastq,tar,metadata,blocks,archive,seed}
cp tests/data/fixture_4.fastq tests/data/fixture_2.fasta "$corpus/fastq/"
cp "$fixture" "$corpus/tar/"
cp "$fixture" tests/data/compat/1.5.0/dna_se_fasta.sp \
	tests/data/compat/1.5.0/dna_pe_fastq.sp "$corpus/archive/"
for version in 1.0.0 1.3.6 1.4.0; do
	for format in dna_se_fastq dna_pe_fastq dna_se_fasta; do
		cp "tests/data/compat/$version/$format.sp" \
			"$corpus/archive/${version}_${format}.sp"
	done
done
cp tests/data/compat/legacy/se_fastq.spring \
	tests/data/compat/legacy/pe_fastq.spring \
	tests/data/compat/legacy/se_fasta.spring "$corpus/archive/"

if [[ -n $spring2 ]]; then
	if [[ ! -x $spring2 ]]; then
		echo "SPRING2 executable is missing or not executable: $spring2" >&2
		exit 1
	fi

	inputs=$(mktemp -d)
	trap 'rm -rf "$inputs"' EXIT
	python3 - "$inputs" <<'PY'
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
alphabet = "ACGT"

def sequence(index: int, length: int) -> str:
    return "".join(alphabet[(i + index) % len(alphabet)] for i in range(length))

def write_fastq(path: pathlib.Path, count: int, length: int) -> None:
    with path.open("w", encoding="ascii", newline="\n") as out:
        for i in range(count):
            seq = sequence(i, length)
            out.write(f"@read{i}\n{seq}\n+\n{'I' * length}\n")

def write_fasta(path: pathlib.Path, count: int, length: int) -> None:
    with path.open("w", encoding="ascii", newline="\n") as out:
        for i in range(count):
            out.write(f">read{i}\n{sequence(i, length)}\n")

for mode, length in (("short", 80), ("long", 700)):
    write_fastq(root / f"{mode}_se.fastq", 8, length)
    write_fasta(root / f"{mode}_se.fasta", 8, length)
    write_fastq(root / f"{mode}_pe1.fastq", 8, length)
    write_fastq(root / f"{mode}_pe2.fastq", 8, length)
    write_fastq(root / f"{mode}_r3.fastq", 8, length)
    write_fastq(root / f"{mode}_i1.fastq", 8, length)
    write_fastq(root / f"{mode}_i2.fastq", 8, length)
    write_fasta(root / f"{mode}_pe1.fasta", 8, length)
    write_fasta(root / f"{mode}_pe2.fasta", 8, length)
    write_fasta(root / f"{mode}_r3.fasta", 8, length)
    write_fasta(root / f"{mode}_i1.fasta", 8, length)
    write_fasta(root / f"{mode}_i2.fasta", 8, length)
PY

	encode_seed() {
		local name=$1
		shift
		"$spring2" -c "$@" -o "$corpus/archive/$name.sp" -t 1 -y dna
	}

	for mode in short long; do
		for order in ordered unordered; do
			strip=()
			if [[ $order == unordered ]]; then
				strip=(--strip o)
			fi
			encode_seed "${mode}_se_fastq_${order}" \
				--R1 "$inputs/${mode}_se.fastq" "${strip[@]}"
			encode_seed "${mode}_se_fasta_${order}" \
				--R1 "$inputs/${mode}_se.fasta" "${strip[@]}"
			encode_seed "${mode}_pe_fastq_${order}" \
				--R1 "$inputs/${mode}_pe1.fastq" \
				--R2 "$inputs/${mode}_pe2.fastq" "${strip[@]}"
			encode_seed "${mode}_pe_fasta_${order}" \
				--R1 "$inputs/${mode}_pe1.fasta" \
				--R2 "$inputs/${mode}_pe2.fasta" "${strip[@]}"
			encode_seed "group_${mode}_full_${order}" \
				--R1 "$inputs/${mode}_pe1.fastq" \
				--R2 "$inputs/${mode}_pe2.fastq" \
				--R3 "$inputs/${mode}_r3.fastq" \
				--I1 "$inputs/${mode}_i1.fastq" \
				--I2 "$inputs/${mode}_i2.fastq" "${strip[@]}"
			encode_seed "group_${mode}_fasta_full_${order}" \
				--R1 "$inputs/${mode}_pe1.fasta" \
				--R2 "$inputs/${mode}_pe2.fasta" \
				--R3 "$inputs/${mode}_r3.fasta" \
				--I1 "$inputs/${mode}_i1.fasta" \
				--I2 "$inputs/${mode}_i2.fasta" "${strip[@]}"
		done
	done

	encode_seed group_short_alias \
		--R1 "$inputs/short_pe1.fastq" --R2 "$inputs/short_pe2.fastq" \
		--R3 "$inputs/short_pe1.fastq" --I1 "$inputs/short_i1.fastq"
	encode_seed group_short_index_only \
		--R1 "$inputs/short_pe1.fastq" --R2 "$inputs/short_pe2.fastq" \
		--I1 "$inputs/short_i1.fastq"
fi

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
