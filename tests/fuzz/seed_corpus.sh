#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
	echo "Usage: bash tests/fuzz/seed_corpus.sh CORPUS_DIR [SPRING2_EXECUTABLE]" >&2
	exit 1
fi

corpus=$1
spring2=${2:-${SPRING2_EXECUTABLE:-}}
fixture_dir=data/mint/1.4.0
fixture=$fixture_dir/dna_se_fastq.sp
mkdir -p "$corpus"/{fastq,tar,metadata,blocks,archive,seed}
cp data/fixtures/fixture_4.fastq data/fixtures/fixture_2.fasta "$corpus/fastq/"
cp "$fixture" "$corpus/tar/"
cp "$fixture" "$fixture_dir/dna_se_fasta.sp" \
	"$fixture_dir/dna_pe_fastq.sp" "$corpus/archive/"
for version in 1.0.0 1.3.0 1.4.0; do
	for format in dna_se_fastq dna_pe_fastq dna_se_fasta; do
		cp "data/mint/$version/$format.sp" \
			"$corpus/archive/${version}_${format}.sp"
	done
done
cp data/mint/legacy/se_fastq.spring \
	data/mint/legacy/pe_fastq.spring \
	data/mint/legacy/se_fasta.spring "$corpus/archive/"

if [[ -n $spring2 ]]; then
	if [[ ! -x $spring2 ]]; then
		echo "SPRING2 executable is missing or not executable: $spring2" >&2
		exit 1
	fi

	inputs=$(mktemp -d)
	trap 'rm -rf "$inputs"' EXIT
	for mode in short long; do
		seq_length=80
		if [[ $mode == long ]]; then seq_length=700; fi
		awk -v root="$inputs" -v mode="$mode" -v seq_length="$seq_length" '
			BEGIN {
				fastq = root "/" mode "_se.fastq"
				fasta = root "/" mode "_se.fasta"
				quality = sprintf("%" seq_length "s", "")
				gsub(/ /, "I", quality)
				for (i = 0; i < 8; i++) {
					seq = ""
					for (j = 0; j < seq_length; j++)
						seq = seq substr("ACGT", (i + j) % 4 + 1, 1)
					printf "@read%d\n%s\n+\n%s\n", i, seq, quality > fastq
					printf ">read%d\n%s\n", i, seq > fasta
				}
			}
		'
		for name in pe1 pe2 r3 i1 i2; do
			cp "$inputs/${mode}_se.fastq" "$inputs/${mode}_${name}.fastq"
			cp "$inputs/${mode}_se.fasta" "$inputs/${mode}_${name}.fasta"
		done
	done

	encode_seed() {
		local name=$1
		shift
		"$spring2" -c "$@" -o "$corpus/archive/$name.sp" -t 1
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
LC_ALL=C awk '
	NR % 4 == 2 {
		sub(/\r$/, "")
		lengths[++count] = length($0)
		if (lengths[count] > 255) {
			print "FASTQ sequence length exceeds one byte" > "/dev/stderr"
			exit 1
		}
	}
	END {
		if (lengths[count] > 255) exit 1
		for (i = 1; i <= count; i++) printf "%c", lengths[i]
	}
' data/fixtures/fixture_4.fastq >"$corpus/blocks/quality"
tar -xOf "$fixture" quality_1.0 >>"$corpus/blocks/quality"
printf 'read-id\0' >"$corpus/blocks/packed-id"
printf '\001\000\144\000\000\000' >"$corpus/blocks/fasta-layout"
