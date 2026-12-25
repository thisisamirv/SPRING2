<!-- markdownlint-disable MD024 -->
# Deprecated Assay Compression Workflows

> Historical documentation: these assay-specific compression workflows are no
> longer available. SPRING2 retains decoding support for assay-specific
> archives created by version 1.4.0 and earlier only.

The former CLI assay choices were `dna`, `rna`, `atac`, `bisulfite`, `sc-rna`, `sc-atac`, and `sc-bisulfite`; all seven have checklists below. `auto` selected one of these workflows rather than defining another assay. There was no separate `sc-dna` CLI assay.

These checklists describe former capabilities and evaluation evidence, not current functionality.

Assay selection, short-/long-read processing mode, memory/disk storage route, and order preservation are separate choices. Except for DNA's general baseline checklist, input eligibility describes the specialized transform: an unchecked FASTA, long-read, grouped-member, or N-read item does not mean the general compressor cannot preserve that input within its general format/length limits. Checked test/measurement items refer to the stated cases, not exhaustive coverage or guaranteed performance.

## RNA

- **Input Eligibility**
  - [x] FASTQ
  - [x] Single-end reads
  - [x] Paired-end reads
  - [x] Order preservation
  - [x] Stripped order
  - [x] Memory route
  - [x] Disk route
  - [x] Any confidence level once the assay is selected
  - [x] FASTA (short-read tail side streams contain no quality bytes)
  - [x] Long-read mode (format version 3 when a tail is stripped)
  - [x] Grouped R3/index members (eligible tails are stripped independently in each member when RNA is selected)

- **Transform Eligibility**
  - [x] Exact matching patterns (terminal poly-A/T runs longer than 20 bases)
  - [x] Nonempty residual sequence after transformation
  - [] Short matching patterns (terminal A/T runs of 20 bases or fewer are preserved, not stripped)
  - [ ] Whole-read matching patterns (entirely homopolymer reads are preserved, not tail-stripped)
  - [ ] Tail stripping on reads containing `N` (skipped; the ordinary N-read path preserves them)
  - [ ] Interrupted matching patterns (interrupted A/T tails are preserved, not stripped)
  - [ ] Internal or leading matching patterns (internal or leading A/T runs are preserved, not stripped)

- **Sequence Compression**
  - [x] Remove eligible redundant sequence before encoding (poly-A/T tails)
  - [x] Compress residual sequences with the ordinary SPRING pipeline
  - [x] Self-contained, frequency-prioritized dictionary of sampled 32-base RNA segments for eligible short-read unaligned blocks
  - [ ] **Partial:** Assay-specific biological structure encoding (identical inferred segments can span or be shared across junctions, but no exon or splice annotation is inferred)
  - [ ] Reference-based sequence encoding (exon/junction evidence currently helps assay detection only)
  - [x] Reuse repeated inferred segments beyond exact terminal homopolymers when the complete dictionary cost is beneficial
  - [x] Optionally encode unaligned short reads as two exact pieces of the stored pseudo-reference

The segment dictionary samples approximately one in sixteen reads and ranks
32-base substrings using bounded, collision-approximate per-read counters. It
retains up to 2,048 frequent segments and encodes unaligned short-read blocks
against them; existing alignment encoding handles the remaining reads. Block
selection includes the dictionary's archive overhead and falls back to the
ordinary stream when it does not pay for itself. Segments may span an exon–exon
junction, but are not biological annotations, and the dictionary does not
reconstruct full transcripts. Long-read sequence compression is unchanged.
Split matches use a bounded sampled index of the pseudo-reference, require
two exact forward-orientation pieces of at least 16 bases, and compete against
ordinary and dictionary-coded unaligned blocks. They do not identify
biological exons or junctions, and may be skipped when memory headroom is low.

- **Metadata and Quality Storage**
  - [x] Transform metadata (inferred lengths and a base bitmap for fixed-length short reads; grouped length/base and indices for variable-length short reads; 32-bit length and base for long reads)
  - [x] No-transform representation (unchanged decoded length in fixed-length streams, omitted index in sparse streams, or zero long-read length)
  - [x] Preserve transformed-region qualities (short-read qualities remain in ordinary quality blocks; long-read tail qualities use a side stream)
  - [x] Dedicated side-stream archive members (short-read `tail_inferred_<stream>.bin.bsc` or `tail_sparse_<stream>.bin.bsc`, or long-read `rna_tail_<stream>.<block>.bsc`; older archives use raw sparse or dense tail members)
  - [x] Include transform members only when a transformation occurs
  - [x] Compressed tail metadata and preserved qualities (short-read metadata uses libbsc and qualities remain in ordinary compressed blocks; long-read streams are compressed)
  - [ ] **Partial:** Sparse metadata for transformed reads only (variable-length short-read streams are sparse; fixed-length streams use a compressed bitmap and long-read blocks have a length field per read)
  - [x] Optionally encode common read lengths as per-mate defaults with sparse exceptions
  - [x] Optionally encode positions in frequency-ranked pseudo-reference bins for order-preserving short-read blocks

- **Ordering and Reconstruction**
  - [x] Preserve side-stream order for order-preserving compression
  - [x] Reorder side-stream records with reads for order-stripped compression
  - [x] Restore transformed sequence during decompression (recorded A/T runs)
  - [x] Restore transformed-region qualities during decompression

- **Activation and Composition**
  - [x] Explicit assay selection and automatic detection
  - [x] Lane-specific activation (each primary and grouped R3/index member stores its own tail metadata)
  - [x] Safe interaction and ordering with other enabled transforms (tail removal precedes sc-RNA barcode-prefix removal; reconstruction restores the prefix before the tail)

- **Data Fidelity**
  - [x] Exact lossless sequence, quality, and ID restoration for eligible inputs when those fields are preserved (record order may change with stripped order)
  - [x] Consistent quality binning across residual and transformed regions (short-read tail qualities remain in the full quality string)
  - [x] Omit tail-quality bytes when qualities are stripped
  - [x] Preserve lowercase bases through long-read processing, including stripped tails
  - [x] Preserve input text formatting when read order is kept (including wrapped FASTA sequences, mixed line endings, FASTQ `+` lines, missing final newline, trailing blank line)

- **Safety and Compatibility**
  - [ ] **Partial:** Bounds checking and malformed-metadata rejection (truncated/trailing tail streams and quality/run mismatches are rejected; short-read packed tail values are not fully checked against valid transform lengths)
  - [x] Backward-compatible decoding and versioned format changes (new sparse short-read and long-read tails use format 3; earlier pre-release version 3 readers lack required support)
  - [x] CLI and streaming-reader support (shared reconstruction pipeline)
  - [x] Preserve supplied cross-lane association without relying on unique or preserved IDs (new grouped archives use a shared permutation, not ID-based input realignment; affected legacy archives require recoverable IDs)

- **Resource Usage**
  - [x] Resource guardrails (strict tracked-heap budget and thread-stack reservation; Spring-owned archive/workspace writes, including pthash external-memory spills, check live free space and preserve a reserve of 1% of filesystem capacity, clamped to 16 MiB–1 GiB; estimates remain advisory, while OS/runtime memory and concurrent external disk use are outside the guarantee)
  - [ ] **Partial:** Bounded disk-route memory for tail reordering (short-read tail reordering still loads complete temporary streams and sparse records; long-read tails are processed by block)
  - [x] Fully in-memory operation on the memory route (compression intermediates stay in RAM; the final archive is written to disk)
  - [ ] **Partial:** Chunked processing and parallelism (block ingestion and parallel side-stream packing are implemented; tail reordering is not fully chunked)
  - [x] Bound segment sampling to a fixed-size counter table and skip optional dictionary attempts when memory headroom is insufficient
  - [x] Cooperative cancellation checks in input and RNA-tail loops every 256 records and tail permutation every 4096 records; individual blocking operations and overall response time remain unbounded
  - [x] Failure cleanup (shared workflow exception paths clean disk workspaces)

- **Effectiveness and Validation**
  - [ ] Demonstrated total archive-size improvement, including side-stream overhead (the evaluated RNA sample produced a larger archive than DNA)
  - [x] Compression/decompression throughput measurements (single-run fixture sample below; not a representative benchmark suite)
  - [ ] **Partial:** Transform activation rate and bases removed (the archive records a boolean activation flag; counts were measured offline below, but runtime RNA counters are not reported)
  - [x] Round-trip coverage for evaluated modes and edge cases (RNA/sc-RNA, preserved/stripped order, quality binning, stripped qualities, grouped alignment, and tail eligibility)
  - [ ] Comprehensive assay-specific validation matrix (dedicated cancellation, malformed-tail, and all input-format combinations are not covered by the evaluated tests)

### Evaluation Evidence

- Passed `unit_assay`, `unit_preprocess`, `integration_assay`, and `integration_compat` during the RNA evaluation.
- Verified RNA FASTA tail activation and round trips for explicit and automatic assay selection, paired memory/disk routes, preserved/stripped order, and wrapped sequences.
- Verified long-read RNA FASTQ/FASTA tail activation and round trips across memory/disk routes, ordering modes, quality binning, stripped qualities, and long or lowercase tails.
- Verified grouped RNA tail activation and cross-lane round trips for R3, I1, and I2 across short/long reads, FASTQ/FASTA, memory/disk routes, and both ordering modes.
- Automatic detection treats grouped lanes as single-cell layout evidence; use `--assay rna` for grouped bulk RNA tail stripping. The sc-RNA workflow continues to exclude secondary members.
- Inspected [RNA transform rules](../../deprecated/assays/assay_rna.cpp), [preprocessing](../../src/preprocess/input_preparation.cpp), [tail reordering](../../src/reorder/quality_id_reordering.cpp), and [reconstruction](../../src/decompression/archive_record_reconstruction.cpp).
- Before sparse tails were introduced, compared the first 5,000 reads of [fixture_16.fastq.gz](../../tests/data/fixture_16.fastq.gz), expanded to a 929,668-byte FASTQ sample: forced memory route, two threads, preserved order, default compression level, one timed run per assay. Both decoded outputs matched the sample's SHA-256.

| Selected assay | Archive bytes | Compression seconds | Decompression seconds |
| --- | ---: | ---: | ---: |
| DNA | 144,384 | 0.917 | 0.125 |
| RNA | 158,208 | 0.973 | 0.168 |

Before sparse tails, RNA was approximately 9.6% larger on this sample. Its dense tail stream contained 5,000 records, 63 stripped reads (1.26%), and 3,799 stripped bases. The stream occupied 13,799 bytes: 10,000 bytes of per-read metadata plus 3,799 bytes of tail qualities.

On all 250,000 reads of that fixture, a two-thread, order-preserving disk-route RNA run produced a 4,544,512-byte archive with dense tails and a 4,056,064-byte archive with sparse tails. The tail members were 672,586 and 184,298 bytes respectively; both decoded byte-for-byte. These measurements do not establish benefits across RNA datasets.

For the 71,933,440-read ENCSR284QGB dataset, single lossless, order-preserving,
four-thread disk-route runs produced 751,685,120 bytes with DNA, 776,668,160
bytes with raw sparse RNA tails, and 753,606,656 bytes with compressed sparse
tail metadata and full qualities in the main quality blocks. The last archive
passed a full sequence, quality, ID, and container audit. The measured writer
still copied tail qualities into a temporary intermediate; the subsequent
intermediate-only cleanup did not alter the archive format.

## sc-RNA

Uses three specialized transforms: primary-read poly-A/T tail stripping, fixed-width R1 barcode-prefix extraction when no external barcode source is supplied, and grouped index-ID suffix reconstruction from I1/I2 sequences.

- **Input Eligibility**
  - [x] FASTQ
  - [x] Single-end reads
  - [x] Paired-end reads
  - [x] Order preservation
  - [x] Stripped order
  - [x] Memory route
  - [x] Disk route
  - [x] Any confidence level once the assay is selected
  - [ ] **Partial:** FASTA (short FASTA supports barcode-prefix extraction; poly-A/T stripping is disabled)
  - [ ] Long-read mode (specialized transforms disabled; general lossless compression remains available)
  - [ ] **Partial:** Grouped R3/index members (index members support ID-suffix reconstruction; neither R3 nor indexes receive primary-read tail or barcode-prefix stripping)

- **Transform Eligibility**
  - [x] Exact matching patterns (terminal poly-A/T runs longer than 20 bases; index-ID suffix exactly matching I1 or I1+I2)
  - [x] Nonempty residual sequence after transformation (R1 must remain longer than the extracted prefix; tail stripping is skipped if it would violate that requirement)
  - [x] Configurable fixed-width prefix (`--cb-len`, default 16; zero disables extraction)
  - [x] External barcode-source handling (I1 or an external source disables R1 prefix extraction)
  - [ ] **Partial:** Short matching patterns (positive barcode-prefix widths are configurable; A/T tails of 20 bases or fewer are not stripped)
  - [ ] **Partial:** Whole-read matching patterns (entirely homopolymer reads are not tail-stripped; prefix extraction still requires a residual sequence)
  - [ ] **Partial:** Specialized transforms on reads containing `N` (barcode extraction can operate on them; tail stripping skips them; original N-containing sequences remain recoverable)
  - [ ] Interrupted matching patterns (interrupted A/T tails are not stripped; mismatching index suffixes are left unstripped)
  - [ ] **Partial:** Internal or leading matching patterns (leading R1 prefixes are extracted; internal or leading A/T runs are not tail-stripped)

- **Sequence Compression**
  - [x] Remove eligible redundant sequence before encoding (poly-A/T tails and R1 barcode prefixes)
  - [x] Compress residual sequences with the ordinary SPRING pipeline
  - [x] Reconstruct redundant identifier content from sequence (grouped index-ID suffixes)
  - [ ] Assay-specific sequence dictionary (no dedicated cell-barcode or transcript dictionary)
  - [ ] Assay-specific biological structure encoding (no splice-aware encoding)
  - [ ] Reference-based sequence encoding (reference evidence helps assay detection only)
  - [ ] Exploit additional assay-specific redundancy beyond the primary transforms (no dedicated UMI encoding or cell/transcript-based read grouping)

- **Metadata and Quality Storage**
  - [x] Packed transform metadata (tail length/base fields, fixed barcode-prefix length, and transform flags)
  - [x] No-transform representation (omitted tail index; unstripped index IDs retain their suffix)
  - [x] Preserve transformed-region qualities (barcode qualities use a side stream; tail qualities remain in ordinary quality blocks)
  - [x] Dedicated side-stream archive members (`cb_prefix.dna.bsc`, optional `cb_prefix.qual.bsc`, and `tail_sparse_1.bin.bsc`/`tail_sparse_2.bin.bsc`; older archives use raw sparse or dense tail members)
  - [x] Include transform members only when a transformation occurs
  - [x] Compressed metadata and preserved qualities (barcode and tail metadata use libbsc)
  - [x] Sparse metadata for optionally transformed reads only
  - [x] Avoid barcode-quality storage when qualities are stripped
  - [x] Avoid a separate index-suffix payload (reconstruct it from the stored index sequences)

- **Ordering and Reconstruction**
  - [x] Preserve side-stream order for order-preserving compression
  - [x] Reorder side-stream records with reads for order-stripped compression
  - [x] Restore transformed sequence during decompression (prepend barcode prefixes, then append A/T tails)
  - [x] Restore transformed-region qualities during decompression
  - [x] Restore stripped grouped index-ID suffixes from aligned I1/I2 reads
  - [x] Preserve unstripped IDs when only some batches qualify for suffix stripping

- **Activation and Composition**
  - [x] Explicit assay selection and automatic detection
  - [x] Lane-specific activation (prefix extraction on primary R1; tails on primary R1/R2; suffix reconstruction on index members)
  - [x] Safe interaction and ordering with other enabled transforms (tail removal precedes prefix extraction; an external barcode source disables prefix extraction)
  - [x] Verify both index sequences before stripping paired I1+I2 suffixes (defer I1 ID encoding until I2 is available)
  - [x] Reject ambiguous unstripped colon-ending IDs when they would conflict with suffix reconstruction

- **Data Fidelity**
  - [x] Exact lossless sequence, quality, and ID restoration for eligible inputs when those fields are preserved (record order may change with stripped order)
  - [x] Consistent quality binning across residual and transformed regions (barcode qualities are explicitly binned; tail qualities remain in the quality string)
  - [x] Omit tail and barcode quality bytes when qualities are stripped (stripped fields are intentionally not recoverable)
  - [x] Preserve lowercase bases through the general long-read fallback (specialized transforms disabled)
  - [x] Preserve input text formatting when read order is kept (mixed line endings, FASTQ `+` lines, missing final newline, trailing blank line)

- **Safety and Compatibility**
  - [ ] **Partial:** Bounds checking and malformed-metadata rejection (barcode stream sizes, truncated/trailing payloads, short R1 inputs, and ambiguous index IDs are checked; inherited tail-length semantic validation remains incomplete)
  - [x] Backward-compatible decoding and versioned format changes (existing barcode, tail, and index-reconstruction fields retained; creator/parameter versions checked)
  - [x] CLI and streaming-reader support (shared reconstruction pipeline)
  - [x] Preserve supplied cross-lane association without relying on unique or preserved IDs (new grouped archives use shared ordering, not ID-based input realignment; affected legacy archives still require recoverable IDs)

- **Resource Usage**
  - [x] Resource guardrails (strict tracked-heap budget and thread-stack reservation; Spring-owned archive/workspace writes, including pthash external-memory spills, check live free space and preserve a reserve of 1% of filesystem capacity, clamped to 16 MiB–1 GiB; estimates remain advisory, while OS/runtime memory and concurrent external disk use are outside the guarantee)
  - [ ] **Partial:** Bounded disk-route memory for barcode and tail reordering (both still load full side streams, even on the disk route)
  - [x] Fully in-memory operation on the memory route (compression intermediates stay in RAM; final archive output is written to disk)
  - [ ] **Partial:** Chunked processing and parallelism (block ingestion and parallel encoding exist; barcode and tail side streams are not fully chunked)
  - [x] Cooperative cancellation checks in barcode, index-suffix, and tail preprocessing every 256 records and side-stream permutation every 4096 records; blocking BSC calls and overall response time remain unbounded
  - [x] Failure cleanup (shared workflow exception paths clean disk workspaces)

- **Effectiveness and Validation**
  - [ ] Demonstrated total archive-size improvement, including side-stream overhead (both evaluated sc-RNA samples were larger than DNA)
  - [x] Reduced redundant index-ID payload (existing grouped integration test compares the stored ID block against DNA)
  - [x] Compression/decompression throughput measurements (single-run fixture samples below; not a representative benchmark suite)
  - [ ] **Partial:** Transform activation rate and bases removed (preview exposes transform flags and barcode width; per-transform runtime rates and base totals are not reported)
  - [x] Round-trip coverage for evaluated modes and edge cases (prefix/tail composition, grouped index reconstruction, preserved/stripped order, both routes, quality modes, low confidence, and short-read rejection)
  - [ ] Comprehensive assay-specific validation matrix (dedicated cancellation, malformed-stream, and all format/layout combinations are not covered)

### Evaluation Evidence

- The `unit_assay`, `unit_preprocess`, `integration_assay`, and `integration_compat` suites passed during the preceding RNA evaluation; those suites include sc-RNA activation, quality, prefix, and grouped-index cases.
- Inspected [sc-RNA activation and index helpers](../../deprecated/assays/assay_sc_rna.cpp), [prefix/index preprocessing](../../src/preprocess/input_preparation.cpp), [barcode/tail reordering](../../src/reorder/quality_id_reordering.cpp), and [reconstruction](../../src/decompression/archive_record_reconstruction.cpp).
- Verified an exact SHA-256 round trip for a two-record short FASTA input with `sc-rna`: preview confirmed a 16-base extracted prefix and no tail stripping.
- Compared the first 5,000 fragments of [fixture_12_R1.fastq.gz](../../tests/data/fixture_12_R1.fastq.gz) and [fixture_12_R2.fastq.gz](../../tests/data/fixture_12_R2.fastq.gz), with and without [I1](../../tests/data/fixture_12_I1.fastq.gz)/[I2](../../tests/data/fixture_12_I2.fastq.gz). Inputs were expanded to FASTQ; each run used forced memory routing, two threads, preserved order, and the default compression level. Every decoded lane matched its sample's SHA-256.
- Preview confirmed prefix extraction and tail stripping in the paired sc-RNA archive. In the grouped archive, external I1 disabled prefix extraction; tail stripping and index-ID reconstruction were active.

| Input layout | Selected assay | Archive bytes | Compression seconds | Decompression seconds |
| --- | --- | ---: | ---: | ---: |
| R1/R2 | DNA | 360,960 | 1.315 | 0.204 |
| R1/R2 | sc-RNA | 381,440 | 1.241 | 0.218 |
| R1/R2/I1/I2 | DNA | 413,184 | 2.098 | 0.397 |
| R1/R2/I1/I2 | sc-RNA | 435,200 | 2.212 | 0.339 |

sc-RNA archives were approximately 5.7% larger for paired input and 5.3% larger for grouped input on these samples. Each timing is one run, so timing differences do not establish a general speed benefit or regression. The RNA-only benchmark above must not be treated as a sc-RNA result.

## Bisulfite

Uses conversion-aware dictionary keys/read matching and ternary packing of encoded contig sequences. The startup sample selects one shared C- or G-depleted alphabet for both mates, including weak or mixed depletion. Retained bases outside that alphabet are encoded as escapes, not discarded or chemically converted.

- **Input Eligibility**
  - [x] FASTQ
  - [x] Single-end reads
  - [x] Paired-end reads
  - [x] Order preservation
  - [x] Stripped order
  - [x] Memory route
  - [x] Disk route
  - [x] Any confidence level once the assay is selected
  - [x] Short-read FASTA
  - [ ] Long-read mode (the general long-read compressor preserves input but does not use specialized short-read matching/ternary packing)
  - [x] Grouped R3/index members (inherited bisulfite labels enable the same short-read workflow; each member selects its own alphabet from its sample)

- **Transform Eligibility**
  - [x] Conversion-aware read matching (dictionary keys and distance comparisons treat C/T or G/A as equivalent; original bases remain lossless)
  - [x] Retained bases outside the selected alphabet (lossless escape encoding)
  - [x] Weak and mixed depletion (specialized encoding remains enabled)
  - [x] Whole-read matching patterns and homopolymers (no tail/prefix removal requiring a residual sequence)
  - [x] Reads containing `N` (preserved through the ordinary N-read encoding path, not packed as ternary contig bases)
  - [x] Internal and leading matching patterns (conversion-aware matching is not restricted to terminal runs)
  - [N/A] Nonempty residual sequence after stripping (no sequence is stripped)
  - [N/A] Minimum removable-pattern length (packing operates on groups of bases, not removable motifs)
  - [N/A] Interrupted removable patterns (no motif-stripping transform)
  - [ ] Independent alphabet selection per mate or per read (current configuration assigns the same selected base to both mates)

- **Sequence Compression**
  - [N/A] Remove redundant sequence before encoding (original bases are retained)
  - [x] Use the ordinary SPRING contig, mismatch, singleton, quality, and ID pipeline
  - [x] Assay-specific dictionary-key matching (collapse C/T or G/A distinctions for lookup)
  - [x] Assay-specific sequence representation (five ternary bases per byte when a group contains no escape base; not methylation-context encoding)
  - [x] Lossless full-alphabet escapes (marker plus a two-byte, two-bit-per-base payload for a group containing the selected escape base)
  - [x] Encode a final partial group through the escape format
  - [ ] Reference-based sequence encoding (reference evidence is used for assay detection, not reference-based compression)
  - [ ] Dedicated methylation-position or methylation-context encoding
  - [ ] Adaptive binary/ternary selection based on actual packed size (escape-heavy groups can outweigh ternary savings)
  - [ ] Separate alphabets for oppositely depleted mates or mixed-strand populations

- **Metadata and Quality Storage**
  - [x] Packed transform metadata (ternary-enable flag, selected escape base, depleted-base fields, and sequence counts)
  - [x] Explicit in-band escape marker (243) for groups requiring full-alphabet encoding
  - [x] Compressed sequence payloads (packed chunks use the ordinary libbsc pipeline)
  - [x] Separate quality and ID encoding (bisulfite packing does not extract or alter qualities)
  - [x] Avoid transform-specific quality side streams
  - [N/A] Dedicated stripped-region side-stream members (there are no stripped regions)
  - [N/A] Include stripping members only when stripping occurs
  - [N/A] Sparse per-read stripping metadata (alphabet configuration is shared and escapes are in-band)
  - [ ] Escape coding smaller than a full three-byte group payload

- **Ordering and Reconstruction**
  - [x] Preserve input record order for order-preserving compression
  - [x] Keep sequence, quality, and ID records aligned for order-stripped compression
  - [x] Restore original sequence from ternary/escape payloads and ordinary mismatch data
  - [x] Preserve retained C/G bases (no lossy C-to-T or G-to-A rewriting of the recovered sequence)
  - [x] Restore quality and ID fields through the ordinary reconstruction pipeline
  - [N/A] Restore stripped-region qualities (no quality-region extraction)

- **Activation and Composition**
  - [x] Explicit assay selection and automatic detection
  - [x] Activate specialized encoding regardless of confidence once bisulfite is selected
  - [x] Select C or G from startup depletion evidence (uniform detected alphabets are preferred; otherwise compare sampled C/T and G/A ratios)
  - [x] Safe composition with ordinary paired-end, quality, ID, and grouped-order workflows
  - [ ] Primary-read-only transform activation (grouped secondary members are not excluded from bisulfite encoding)
  - [ ] Disable specialized encoding automatically when it increases total archive size

- **Data Fidelity**
  - [x] Exact lossless sequence, quality, and ID restoration for eligible inputs when those fields are preserved (record order may change with stripped order)
  - [x] Consistent quality binning (the ordinary quality pipeline handles all bases; there are no extracted quality regions)
  - [x] Support ID/quality stripping without transform-specific side streams (stripped fields are intentionally not recoverable)
  - [x] Preserve lowercase bases through the general long-read fallback (specialized short-read encoding is bypassed)
  - [x] Preserve input text formatting when read order is kept (mixed line endings, FASTQ `+` lines, missing final newline, trailing blank line)

- **Safety and Compatibility**
  - [ ] **Partial:** Bounds checking and malformed-metadata rejection (truncated escape payloads, decoded base-count mismatches, trailing packed bytes, and invalid metadata escape bases are rejected; noncanonical escape-marker values and unused padding bits are not fully validated)
  - [x] Backward-compatible decoding and versioned format changes (older metadata defaults to C-escape packing when the escape-base field is absent; creator/parameter versions are checked)
  - [x] CLI and streaming-reader support (shared packed-sequence decoder)
  - [x] Preserve supplied cross-lane association without relying on unique or preserved IDs (new grouped archives use shared ordering, not ID-based input realignment; affected legacy archives require recoverable IDs)

- **Resource Usage**
  - [x] Resource guardrails (strict tracked-heap budget and thread-stack reservation; Spring-owned archive/workspace writes, including pthash external-memory spills, check live free space and preserve a reserve of 1% of filesystem capacity, clamped to 16 MiB–1 GiB; estimates remain advisory, while OS/runtime memory and concurrent external disk use are outside the guarantee)
  - [x] Fully in-memory operation on the memory route (compression intermediates stay in RAM; final archive output is written to disk)
  - [x] Chunked processing and parallelism (standard reorder/encoder shards and parallel packed-chunk processing)
  - [x] Cooperative cancellation checks in shared sequence packing every 4096 bases; blocking operations and overall response time remain unbounded
  - [x] Failure cleanup (shared workflow exception paths clean disk workspaces)

- **Effectiveness and Validation**
  - [ ] Demonstrated total archive-size improvement, including escape overhead (the evaluated mixed-strand sample was slightly larger than DNA)
  - [x] Compression/decompression throughput measurements (single-run fixture sample below; not a representative benchmark suite)
  - [ ] **Partial:** Transform usage metrics (metadata records configuration, but per-group escape rates and actual ternary savings are not reported)
  - [N/A] Bases removed (the transform changes representation, not sequence length)
  - [x] Round-trip coverage for evaluated modes and edge cases (mixed paired reads, retained C/G, N-containing reads, both orders/routes, and short FASTA)
  - [x] Unit coverage for depletion selection, dictionary masking, and packed decoding bounds
  - [ ] Comprehensive assay-specific validation matrix (dedicated streaming, cancellation, grouped-secondary, and all quality/format combinations are not covered by the evaluated bisulfite-specific cases)

### Evaluation Evidence

- The preceding `unit_assay` and `integration_assay` runs passed, including depletion-selection and mixed paired bisulfite round-trip cases. Also passed `unit_reorder`, `unit_encoder`, and `unit_decompress_archive_io` during this evaluation.
- Inspected [bisulfite selection](../../deprecated/assays/assay_bisulfite.cpp), [dictionary masking](../../src/compression/bitset_dictionary.h), [distance masking](../../src/common/hamming_bitset.h), [ternary packing](../../src/encode/encoder.cpp), and [packed decoding](../../src/decompression/decompress_archive_io.cpp).
- Verified an exact SHA-256 round trip for a two-record short FASTA input with `bisulfite`.
- Compared the first 5,000 fragments of [fixture_14_R1.fastq.gz](../../tests/data/fixture_14_R1.fastq.gz) and [fixture_14_R2.fastq.gz](../../tests/data/fixture_14_R2.fastq.gz). Inputs were expanded to FASTQ; each run used forced memory routing, two threads, preserved order, and the default compression level. Both decoded mates matched their samples' SHA-256.

| Selected assay | Archive bytes | Compression seconds | Decompression seconds |
| --- | ---: | ---: | ---: |
| DNA | 410,112 | 1.845 | 0.350 |
| Bisulfite | 412,160 | 2.229 | 0.993 |

Bisulfite was approximately 0.5% larger on this mixed-strand sample. These are single-run timings, not evidence of a general throughput difference. Ternary packing saves space only when its smaller alphabet groups outweigh escape overhead; no automatic archive-size-based fallback currently enforces that tradeoff.

## ATAC

- **Input Eligibility**
  - [x] Order preservation
  - [x] Order stripping (adapter side records follow the read permutation)
  - [x] Single-end input
  - [x] Paired-end input
  - [x] FASTQ
  - [ ] FASTA (excluded from adapter stripping; general sequence compression remains available)
  - [x] Short-read mode
  - [ ] Long-read mode (excluded from adapter stripping; general long-mode compression remains available)
  - [x] Memory compression route
  - [x] Disk compression route
  - [x] Grouped primary read lanes
  - [ ] Grouped R3/index members (compressed and aligned normally; members marked `read3-group` or `index-group` are excluded only from adapter stripping)

- **Transform Eligibility**
  - [x] Exact matching patterns (terminal prefixes of `CTGTCTCTTATACACATCT` or `AGATGTGTATAAGAGACAG`)
  - [x] Minimum removable-pattern length (12 bases; recognized overlaps are 12-19 bases)
  - [x] Nonempty residual sequence after stripping (at least one base must remain)
  - [x] Partial terminal matching patterns (search longest overlaps for the first adapter before the second)
  - [ ] Interrupted or mismatched removable patterns (no mismatch-tolerant stripping)
  - [ ] Adapter stripping on reads containing `N` (skipped; ordinary N-read encoding preserves them)
  - [ ] Internal and leading matching patterns (internal motifs can support detection but are not stripped)
  - [ ] Arbitrary adapter sequences or read-through continuing beyond the recognized terminal prefix
  - [ ] Minimum stripping-yield requirement (the active caller supplies zero minimum-read and average-removed-base thresholds, overriding the sampling helper's defaults of 1,024 reads and one base per eligible read)

- **Sequence Compression**
  - [x] Remove redundant sequence before encoding (strip recognized terminal adapter bases)
  - [x] Use the ordinary SPRING contig, mismatch, singleton, quality, and ID pipeline for residual reads
  - [x] Assay-specific sequence representation (adapter identity and overlap replace known terminal bases; not genomic fragment/insertion-site encoding)
  - [ ] Assay-specific dictionary-key matching (ordinary residual-read matching)
  - [ ] Reference-based sequence encoding (reference-based promoter enrichment supports detection, not an ATAC-specific archive representation)
  - [ ] Dedicated fragment-length, insertion-site, or nucleosome-pattern encoding
  - [ ] Dedicated cell-barcode or UMI encoding in bulk ATAC (not implemented; sc-ATAC also lacks dedicated barcode/UMI encoding)

- **Metadata and Quality Storage**
  - [x] Packed transform metadata (one byte per read: `(overlap << 1) | adapter_id`; zero means unstripped)
  - [x] Dedicated stripped-region side-stream members (`atac_adapter_1.bin.bsc` and, for paired input, `atac_adapter_2.bin.bsc`)
  - [x] Compressed side-stream payloads (libbsc compresses marker bytes and removed qualities)
  - [x] Include stripping members only when stripping occurs (completed adapter streams are discarded when no adapters were stripped)
  - [x] Separate quality and ID encoding for residual reads
  - [x] Store stripped-region qualities after configured quality binning
  - [x] Restore adapter bases without a separate raw adapter-sequence stream
  - [ ] Sparse per-read stripping metadata (active streams also contain markers for unstripped reads)
  - [ ] Avoid stripped-region quality storage when qualities are stripped (the side-record writer still emits filler `I` characters)

- **Ordering and Reconstruction**
  - [x] Preserve input record order for order-preserving compression
  - [x] Keep sequence, quality, ID, and adapter records aligned for order-stripped compression
  - [x] Separate adapter records for each mate
  - [x] Restore original sequence from the known adapter prefix and stored overlap
  - [x] Restore stripped-region qualities before writing each short-read record
  - [x] Keep paired association when order is stripped
  - [x] Grouped secondary members follow the shared primary permutation through the general grouped workflow (excluded R3/index members do not run the transform)

- **Activation and Composition**
  - [x] Explicit assay selection and automatic detection
  - [x] Activate eligible stripping regardless of confidence once `atac` is selected
  - [x] Record actual transform activation in archive metadata and preview (`atac_adapters_stripped`)
  - [x] Leave the activation flag unset when no read is stripped
  - [x] Safe composition with ordinary paired-end, quality, ID, and grouped-order workflows
  - [x] Primary-read-only transform activation (grouped R3/index members are excluded)
  - [N/A] Other assays' specialized transforms in bulk ATAC (RNA poly-A/T stripping, sc-RNA barcode-prefix extraction, and bisulfite ternary encoding are not enabled)
  - [ ] Per-chunk adaptive transform selection (the adapter decision is latched)
  - [ ] Disable specialized encoding automatically when it increases total archive size

- **Data Fidelity**
  - [x] Exact lossless sequence, quality, and ID restoration for eligible inputs when those fields are preserved (record order may change with stripped order)
  - [x] Consistent quality binning (removed qualities are extracted after binning; evaluated decoded mates matched ordinary DNA mode)
  - [x] Retain internal motifs, N-containing reads, and terminal overlaps below the minimum without adapter removal
  - [x] Stripped IDs through the ordinary pipeline
  - [ ] Avoid adapter-side quality bytes when qualities are stripped (stripping is supported, but removed bases still get filler qualities)
  - [x] Preserve lowercase bases through the general long-read fallback (specialized short-read encoding is bypassed)
  - [x] Preserve input text formatting when read order is kept (mixed line endings, FASTQ `+` lines, missing final newline, trailing blank line)

- **Safety and Compatibility**
  - [ ] **Partial:** Bounds checking and malformed-metadata rejection (bounded cursor reads reject truncation; restoration rejects overlaps longer than the known adapter and mismatched quality lengths; stream exhaustion rejects trailing bytes, but nonzero overlaps below the compressor's 12-base minimum are not rejected)
  - [x] Backward-compatible ordinary decoding when adapter streams are absent
  - [x] CLI and streaming-reader support (shared short-read reconstruction; dedicated ATAC streaming coverage remains limited)
  - [x] Preserve supplied cross-lane association without relying on unique or preserved IDs (new grouped archives use shared ordering, not ID-based input realignment; affected legacy archives require recoverable IDs)
  - [ ] Exhaustive malformed-archive/fuzz coverage for adapter side streams
  - [ ] Independent ATAC-specific historical archive compatibility matrix

- **Resource Usage**
  - [x] Resource guardrails (strict tracked-heap budget and thread-stack reservation; Spring-owned archive/workspace writes, including pthash external-memory spills, check live free space and preserve a reserve of 1% of filesystem capacity, clamped to 16 MiB–1 GiB; estimates remain advisory, while OS/runtime memory and concurrent external disk use are outside the guarantee)
  - [ ] **Partial:** Bounded disk-route memory for adapter side-stream permutation (it still loads full streams and per-read quality strings, even on the disk route)
  - [x] Fully in-memory operation on the memory route (compression intermediates stay in RAM; final archive output is written to disk)
  - [ ] **Partial:** Chunked processing and parallelism (ordinary encoding is chunked/parallel, but adapter side-stream reordering builds whole-stream record vectors and reordered copies)
  - [ ] Avoid repeated side-stream compression (stripped-order processing expands the completed libbsc stream, permutes records, and recompresses it)
  - [ ] Fully streaming adapter handling on the disk route (whole-stream reorder allocations remain)
  - [ ] Exact ATAC-specific resource model including all marker bytes, quality strings, and permutation copies
  - [x] Cooperative cancellation checks in adapter matching every 256 records and side-stream permutation every 4096 records; BSC calls cannot be interrupted mid-call, so overall response time remains unbounded
  - [x] Failure cleanup (shared workflow exception paths clean disk workspaces)
  - [REJECT] Comprehensive peak-memory/disk profiling across read lengths, adapter rates, and thread counts

- **Effectiveness and Validation**
  - [ ] Demonstrated total archive-size improvement, including side-stream and container overhead (the evaluated sample was slightly larger than DNA)
  - [x] Compression/decompression throughput measurements (single-run fixture sample below; not a representative benchmark suite)
  - [ ] **Partial:** Transform usage metrics (preview records activation; detection/debug sample statistics do not provide exhaustive full-run transformed-read/base counters)
  - [x] Bases removed measured for the evaluated sample (offline exact-match counts below)
  - [x] Round-trip coverage for evaluated modes and edge cases (existing bulk-ATAC and sparse-read-through tests; evaluated real paired lossless input, binned qualities, and order-stripped disk recovery)
  - [x] Unit coverage for terminal/internal matching, both adapters, eligibility, sampling-helper behavior, detector bounds, and quality-length validation
  - [ ] Comprehensive assay-specific validation matrix (dedicated streaming, cancellation, grouped-secondary, and all quality/format combinations are not covered; grouped sc-ATAC tests are additional evidence, not a substitute for bulk-ATAC coverage)
  - [ ] Representative compression benchmark across adapter rates, sizes, quality/strip modes, routes, thread counts, and assay subtypes

### Evaluation Evidence

- Inspected [adapter eligibility, detection, sampling, and restoration](../../deprecated/assays/assay_atac.cpp), [ATAC preprocessing and side-stream storage](../../src/preprocess/input_preparation.cpp), [adapter side-stream reordering](../../src/reorder/quality_id_reordering.cpp), [short-read reconstruction and stream checks](../../src/decompression/archive_record_reconstruction.cpp), and [preview metadata](../../src/archive/inspection/archive_preview.cpp).
- Existing coverage reviewed: [ATAC unit tests](../../deprecated/tests/assay_unit_tests.cpp) and [bulk-ATAC and sparse-read-through integration tests](../../deprecated/tests/assay_integration_tests.cpp). The preceding `unit_assay`, `unit_preprocess`, `integration_assay`, and `integration_compat` runs passed.
- Compared the first 5,000 fragments of [fixture_18_R1.fastq.gz](../../tests/data/fixture_18_R1.fastq.gz) and [fixture_18_R2.fastq.gz](../../tests/data/fixture_18_R2.fastq.gz). Inputs were expanded to FASTQ; each run used forced memory routing, two threads, preserved order, and the default compression level. Both decoded mates matched their samples' SHA-256; preview confirmed adapter stripping was active.

| Selected assay | Archive bytes | Compression seconds | Decompression seconds |
| --- | ---: | ---: | ---: |
| DNA | 283,648 | 1.640 | 0.366 |
| ATAC | 284,160 | 1.894 | 0.401 |

- Offline exact-match counting found 138 stripped R1 reads / 2,135 bases and 144 stripped R2 reads / 2,223 bases: 282 of 10,000 reads (2.82%), with 4,358 bases removable. The compressed adapter side members were 408 and 410 bytes; their combined raw representation would include 10,000 marker bytes plus 4,358 quality bytes.
- Supplemental validation on the same sample: both decoded mates with `-q ill_bin` matched DNA mode by SHA-256; order-stripped disk-route recovery matched the input multiset of 5,000 paired FASTQ records.

ATAC was 512 bytes (0.2%) larger on this sample despite active stripping. These are single-run timings, not evidence of a general throughput difference. Known-base removal does not guarantee a smaller complete archive, and no automatic archive-size-based fallback currently enforces that tradeoff.

## sc-ATAC

- **Input Eligibility**
  - [x] Order preservation
  - [x] Order stripping (adapter records and grouped members follow the primary read permutation)
  - [x] Single-end input
  - [x] Paired-end input
  - [x] FASTQ
  - [ ] FASTA (adapter stripping is disabled; general compression remains available)
  - [x] Short-read mode
  - [ ] Long-read mode (adapter stripping is disabled; general compression remains available)
  - [x] Memory compression route
  - [x] Disk compression route
  - [x] Grouped primary read lanes
  - [ ] **Partial:** Grouped R3/index members (compressed and aligned through the grouped workflow, but excluded from adapter stripping even when R3 contains genomic adapter read-through)

- **Transform Eligibility**
  - [x] Exact matching patterns (terminal prefixes of `CTGTCTCTTATACACATCT` or `AGATGTGTATAAGAGACAG`; sc-ATAC delegates to the bulk-ATAC detector)
  - [x] Minimum removable-pattern length (12 bases; recognized overlaps are 12-19 bases)
  - [x] Nonempty residual sequence after stripping (at least one base must remain)
  - [x] Partial terminal matching patterns (search longest overlaps for the first adapter before the second)
  - [ ] Interrupted or mismatched removable patterns (no mismatch-tolerant stripping)
  - [ ] Adapter stripping on reads containing `N` (skipped; ordinary N-read encoding preserves them)
  - [ ] Internal and leading matching patterns (internal motifs can support detection but are not stripped)
  - [ ] Arbitrary adapter sequences or read-through continuing beyond the recognized terminal prefix
  - [ ] Minimum stripping-yield requirement (the shared caller supplies zero minimum-read and average-removed-base thresholds rather than the sampling helper's nonzero defaults)
  - [ ] Configurable fixed-width barcode extraction (`--cb-len` does not enable sc-RNA's prefix transform for sc-ATAC)
  - [ ] Automatic genomic/barcode-lane role reassignment (the transform follows declared primary R1/R2 lanes; R3 remains an excluded secondary member)

- **Sequence Compression**
  - [x] Remove eligible redundant sequence before encoding (strip recognized adapters on primary reads)
  - [x] Compress residual sequences with the ordinary SPRING contig, mismatch, singleton, quality, and ID pipeline
  - [x] Assay-specific sequence representation (adapter identity and overlap replace known terminal bases; not cell-aware or genomic fragment encoding)
  - [x] Compress barcode/index sequences through the ordinary lane pipeline without altering their bases
  - [ ] Assay-specific sequence dictionary (no dedicated barcode dictionary or cell-aware matching)
  - [ ] Reference-based sequence encoding (reference-based promoter enrichment supports detection only)
  - [ ] Dedicated fragment-length, insertion-site, or nucleosome-pattern encoding
  - [ ] Exploit additional assay-specific redundancy through UMI encoding or cell-based read grouping
  - [ ] Reconstruct redundant index-ID content from index sequences (the existing suffix transform is restricted to sc-RNA)

- **Metadata and Quality Storage**
  - [x] Packed transform metadata (one byte per read: `(overlap << 1) | adapter_id`; zero means unstripped)
  - [x] Separate transformed-region qualities from residual qualities
  - [x] Dedicated side-stream archive members (`atac_adapter_1.bin.bsc` and, for paired input, `atac_adapter_2.bin.bsc` inside the primary reads member)
  - [x] Compressed metadata and quality side streams (shared libbsc adapter-stream compression)
  - [x] Include transform members only when stripping occurs (completed adapter streams are discarded when no adapters were stripped)
  - [x] Restore adapter bases without a separate raw adapter-sequence stream
  - [ ] Sparse metadata for optionally transformed reads only (active streams contain a marker for every primary read, including unstripped reads)
  - [ ] Avoid transformed-region quality storage when qualities are stripped (the side-record writer still emits filler `I` characters)
  - [ ] Dedicated barcode-prefix members or index-ID suffix reconstruction metadata in new sc-ATAC archives

- **Ordering and Reconstruction**
  - [x] Preserve side-stream order for order-preserving compression
  - [x] Reorder adapter records with reads for order-stripped compression
  - [x] Restore transformed sequence and qualities during decompression (sc-ATAC delegates restoration to the bulk-ATAC helper)
  - [x] Maintain separate adapter records for each primary mate
  - [x] Keep grouped R3/index records aligned with primary reads, including when order is stripped
  - [x] Preserve barcode/index sequences and IDs through ordinary reconstruction
  - [N/A] Restore sc-RNA-style stripped barcode prefixes or grouped index-ID suffixes (sc-ATAC does not strip these fields; ordinary reconstruction preserves them)

- **Activation and Composition**
  - [x] Explicit assay selection and automatic detection
  - [x] Activate eligible stripping regardless of confidence once `sc-atac` is selected
  - [x] Combine ATAC detection evidence with single-cell layout evidence (explicit grouped lanes, header tags, or supported sequence/length indicators)
  - [x] Lane-specific activation (primary R1/R2 only; `read3-group` and `index-group` veto stripping)
  - [x] Safe interaction with ordinary paired-end, quality, ID, and grouped-order workflows
  - [x] Record actual stripping in archive preview (`atac_adapters_stripped`); leave the flag unset when nothing was stripped
  - [ ] Barcode-based sorting in new archives (`barcode_sort` is a legacy field, initialized false)
  - [N/A] Other assays' specialized transforms (RNA tail stripping, sc-RNA barcode-prefix extraction, and bisulfite ternary encoding are not enabled)
  - [ ] Per-chunk adaptive transform selection (the shared adapter decision is latched)
  - [ ] Disable specialized encoding automatically when it increases total archive size

- **Data Fidelity**
  - [x] Exact lossless sequence, quality, and ID restoration for eligible inputs when those fields are preserved (record order may change with stripped order)
  - [x] Consistent quality binning across residual and transformed regions (evaluated paired decoded outputs matched DNA mode)
  - [x] Retain internal motifs, N-containing reads, and terminal overlaps below the minimum without adapter removal
  - [x] Preserve grouped association through shared ordering (evaluated four-lane fragment records matched after order-stripped disk recovery)
  - [x] Stripped IDs through the ordinary pipeline without enabling the sc-RNA index-suffix transform
  - [ ] Avoid adapter-side quality bytes when qualities are stripped (stripping is supported, but removed bases still get filler qualities)
  - [x] Preserve lowercase bases through the general long-read fallback (specialized short-read encoding is bypassed)
  - [x] Preserve input text formatting when read order is kept (mixed line endings, FASTQ `+` lines, missing final newline, trailing blank line)

- **Safety and Compatibility**
  - [ ] **Partial:** Bounds checking and malformed-metadata rejection (shared adapter decoder rejects truncation, excessive overlap, mismatched quality lengths, and trailing bytes; nonzero overlaps below the compressor's 12-base minimum are not rejected)
  - [x] Backward-compatible ordinary decoding when adapter streams are absent
  - [x] CLI and streaming-reader support (shared short-read reconstruction; dedicated sc-ATAC streaming coverage remains limited)
  - [x] Preserve supplied cross-lane association without relying on unique or preserved IDs (new grouped archives use shared ordering, not ID-based input realignment; affected legacy archives require recoverable IDs)
  - [ ] Exhaustive malformed-archive/fuzz coverage for sc-ATAC adapter side streams
  - [ ] Comprehensive sc-ATAC-specific historical format/layout/quality compatibility matrix

- **Resource Usage**
  - [x] Resource guardrails (strict tracked-heap budget and thread-stack reservation; Spring-owned archive/workspace writes, including pthash external-memory spills, check live free space and preserve a reserve of 1% of filesystem capacity, clamped to 16 MiB–1 GiB; estimates remain advisory, while OS/runtime memory and concurrent external disk use are outside the guarantee)
  - [ ] **Partial:** Bounded disk-route memory for adapter permutation (it still loads full streams and per-read quality strings, even on the disk route)
  - [x] Fully in-memory operation on the memory route, including grouped shared-order processing (compression intermediates stay in RAM; final archive output is written to disk)
  - [ ] **Partial:** Chunked processing and parallelism (ordinary encoding is chunked/parallel; adapter permutation builds whole-stream record vectors and reordered copies)
  - [ ] Avoid repeated side-stream compression (stripped-order processing expands the completed libbsc stream, permutes records, and recompresses it)
  - [ ] Fully streaming adapter handling on the disk route (whole-stream reorder allocations remain)
  - [ ] Exact sc-ATAC-specific resource model including all marker bytes, quality strings, and permutation copies
  - [x] Cooperative cancellation checks in adapter matching every 256 records and side-stream permutation every 4096 records; BSC calls cannot be interrupted mid-call, so overall response time remains unbounded
  - [x] Failure cleanup (shared workflow exception paths clean disk workspaces)
  - [REJECT] Comprehensive peak-memory/disk profiling across barcode layouts, adapter rates, sizes, and thread counts

- **Effectiveness and Validation**
  - [ ] Demonstrated total archive-size improvement, including side-stream and grouped-member overhead (both evaluated layouts were larger than DNA)
  - [x] Compression/decompression throughput measurements (single-run fixture samples below; not a representative benchmark suite)
  - [ ] **Partial:** Transform usage metrics (preview exposes activation; sample statistics do not provide exhaustive full-run transformed-read/base counters)
  - [x] Bases removed measured for the evaluated sample (offline exact-match counts below)
  - [x] Round-trip coverage for evaluated modes and edge cases (existing grouped automatic-detection/N-read test; evaluated paired/grouped lossless input, binned qualities, and grouped order-stripped disk recovery)
  - [x] Unit coverage for sc-ATAC grouped-lane eligibility and inherited ATAC matching, detector bounds, and quality-length validation
  - [ ] Comprehensive assay-specific validation matrix (dedicated streaming, cancellation, malformed streams, and all quality/format/layout combinations are not covered)
  - [ ] Representative compression benchmark across barcode layouts, adapter rates, sizes, routes, quality/strip modes, and thread counts

### Evaluation Evidence

- Inspected [sc-ATAC wrappers](../../deprecated/assays/assay_sc_atac.cpp), [shared ATAC helpers](../../deprecated/assays/assay_atac.cpp), [assay and single-cell detection](../../deprecated/assays/assay_detector.cpp), [preprocessing activation](../../src/preprocess/input_preparation.cpp), [side-stream reordering](../../src/reorder/quality_id_reordering.cpp), and [reconstruction](../../src/decompression/archive_record_reconstruction.cpp). The [sc-RNA helpers](../../deprecated/assays/assay_sc_rna.cpp) explicitly exclude sc-ATAC from barcode-prefix and index-suffix transforms.
- `integration_assay` and `integration_compat` passed, including the grouped sc-ATAC automatic-detection round trip with N-containing reads and the historical archive compatibility manifest. A focused run of [ATAC unit cases](../../deprecated/tests/assay_unit_tests.cpp), including sc-ATAC eligibility, passed 14 cases / 54 assertions with `OMP_NUM_THREADS=2`. The broader `unit_assay` CTest run exceeded its 120-second timeout; the focused pass does not establish a full-suite pass.
- Compared the first 5,000 fragments of [fixture_11_R1.fastq.gz](../../tests/data/fixture_11_R1.fastq.gz) and [fixture_11_R2.fastq.gz](../../tests/data/fixture_11_R2.fastq.gz), with and without [R3](../../tests/data/fixture_11_R3.fastq.gz)/[I1](../../tests/data/fixture_11_I1.fastq.gz). Inputs were expanded to FASTQ; each run used forced memory routing, two threads, preserved order, and the default compression level. Every decoded lane matched its sample's SHA-256.
- Preview confirmed adapter stripping in both sc-ATAC archives, with barcode extraction, index-ID suffix reconstruction, and legacy barcode sorting inactive. Nested archive inspection found adapter members only in `reads_group.sp`, not in `read3_group.sp` or `index_group.sp`.

| Input layout | Selected assay | Archive bytes | Compression seconds | Decompression seconds |
| --- | --- | ---: | ---: | ---: |
| R1/R2 | DNA | 140,288 | 1.708 | 0.374 |
| R1/R2 | sc-ATAC | 142,336 | 1.525 | 0.287 |
| R1/R2/R3/I1 | DNA | 294,912 | 5.280 | 0.502 |
| R1/R2/R3/I1 | sc-ATAC | 298,496 | 4.158 | 0.508 |

- Offline exact-match counting found 73 qualifying R1 reads / 1,070 bases and no qualifying R2 reads: 0.73% of the 10,000 primary reads. The compressed primary adapter members were 294 and 58 bytes; their combined raw representation would include 10,000 marker bytes plus 1,070 quality bytes.
- R3 contained another 66 qualifying reads / 970 bases, but that lane is excluded from the transform. Sample lane lengths were R1 50, R2 24, R3 49, and I1 8 bases; the workflow does not automatically reassign genomic and barcode roles.
- Supplemental validation: paired `-q ill_bin` decoded outputs matched DNA mode by SHA-256; grouped order-stripped disk recovery matched the input multiset of 5,000 four-lane FASTQ fragment records.

sc-ATAC archives were approximately 1.5% larger for paired input and 1.2% larger for grouped input on these samples. These were single runs alongside regression testing, so timings do not establish a general throughput benefit or regression. sc-ATAC currently shares bulk ATAC's adapter representation rather than implementing a dedicated cell-aware compression workflow.

## sc-Bisulfite

- **Input Eligibility**
  - [x] FASTQ
  - [x] Single-end reads
  - [x] Paired-end reads
  - [x] Order preservation
  - [x] Stripped order
  - [x] Memory route
  - [x] Disk route
  - [x] Any confidence level once the assay is selected
  - [x] Short-read FASTA
  - [ ] Long-read mode (general lossless compression remains available, but specialized short-read matching/ternary packing is bypassed)
  - [x] Grouped R3/index members (inherited sc-bisulfite labels enable the shared short-read workflow; each independently compressed member selects its own alphabet from its sample)

- **Transform Eligibility**
  - [x] Conversion-aware read matching (dictionary keys and distance comparisons treat C/T or G/A as equivalent, shared with bulk bisulfite; original bases remain lossless)
  - [x] Retained bases outside the selected alphabet (lossless escape encoding)
  - [x] Weak and mixed depletion (specialized encoding remains enabled once the assay is selected)
  - [x] Whole-read matching patterns and homopolymers (no tail/prefix removal requiring a residual sequence)
  - [x] Reads containing `N` (ordinary N-read encoding preserves them; they are not packed as ternary contig bases)
  - [x] Internal and leading matching patterns (conversion-aware matching is not restricted to terminal runs)
  - [N/A] Nonempty residual sequence after stripping (no sequence is stripped)
  - [N/A] Minimum removable-pattern length (packing operates on groups of bases, not removable motifs)
  - [N/A] Interrupted removable patterns (no motif-stripping transform)
  - [ ] Independent alphabet selection per mate or per read (both mates within a member receive the same selected base)
  - [ ] Configurable fixed-width barcode-prefix extraction (intentionally absent because sc-bisulfite layouts vary by protocol; `--cb-len` does not enable the sc-RNA transform)
  - [ ] Conversion-evidence gate for grouped secondary members (currently their inherited assay label enables encoding even without clear conversion evidence)

- **Sequence Compression**
  - [N/A] Remove redundant sequence before encoding (original bases are retained)
  - [x] Use the ordinary SPRING contig, mismatch, singleton, quality, and ID pipeline
  - [x] Assay-specific dictionary-key matching (collapse C/T or G/A distinctions for lookup without rewriting recovered bases)
  - [x] Assay-specific sequence representation (five bases from the selected three-base alphabet per byte; not methylation-context or cell-aware encoding)
  - [x] Lossless full-alphabet escapes (marker 243 plus a two-byte, two-bit-per-base payload when a group contains the selected escape base)
  - [x] Encode a final partial group through the escape format
  - [x] Shared ternary alphabets (C-escape uses A/G/T; G-escape uses A/C/T)
  - [ ] Reference-based sequence encoding (reference evidence supports detection, not reference-based compression)
  - [ ] Dedicated methylation-position or methylation-context encoding
  - [ ] Dedicated barcode dictionary, UMI encoding, or cell-based read grouping
  - [ ] Adaptive binary/ternary selection based on actual packed size
  - [ ] Separate alphabets for oppositely depleted mates or mixed-strand populations

- **Metadata and Quality Storage**
  - [x] Packed transform metadata (ternary-enable flag, selected escape base, depleted-base fields, and sequence counts)
  - [x] Explicit in-band escape marker for groups requiring full-alphabet encoding
  - [x] Compressed sequence payloads (ordinary libbsc packed-chunk compression)
  - [x] Separate quality and ID encoding (the transform does not extract or alter qualities)
  - [x] Avoid transform-specific quality side streams
  - [N/A] Dedicated stripped-region side-stream members (there are no stripped regions)
  - [N/A] Include stripping members only when stripping occurs
  - [N/A] Sparse per-read stripping metadata (alphabet configuration is shared and escapes are in-band)
  - [ ] Escape coding smaller than a full three-byte group payload
  - [ ] Dedicated barcode-prefix members or index-ID suffix reconstruction metadata

- **Ordering and Reconstruction**
  - [x] Preserve input record order for order-preserving compression
  - [x] Keep sequence, quality, and ID records aligned for order-stripped compression
  - [x] Restore original sequence from the shared ternary/escape decoder and ordinary mismatch data
  - [x] Preserve retained C/G bases (no lossy C-to-T or G-to-A rewriting of the recovered sequence)
  - [x] Restore quality and ID fields through the ordinary reconstruction pipeline
  - [x] Keep grouped R3/index records aligned through shared primary ordering
  - [N/A] Restore stripped-region qualities (no quality-region extraction)
  - [N/A] Restore sc-RNA-style stripped barcode prefixes or grouped index-ID suffixes (sc-bisulfite does not strip these fields; ordinary reconstruction preserves them)

- **Activation and Composition**
  - [x] Explicit assay selection and automatic detection
  - [x] Activate specialized encoding regardless of confidence once sc-bisulfite is selected
  - [x] Combine bisulfite chemistry evidence with supported single-cell layout indicators for automatic selection
  - [x] Select C or G from startup depletion evidence (prefer a uniform detected C/G alphabet; otherwise compare sampled C/T and G/A ratios)
  - [x] Delegate sc-bisulfite configuration to the shared bulk-bisulfite helper
  - [x] Safe composition with ordinary paired-end, quality, ID, and grouped-order workflows
  - [ ] Primary-read-only transform activation (grouped secondary members are not excluded)
  - [ ] Barcode-based sorting in new archives (`barcode_sort` is a legacy field initialized false)
  - [N/A] Other assays' specialized transforms (RNA tail stripping, ATAC adapter stripping, and sc-RNA barcode/index transforms are not enabled)
  - [ ] Disable specialized encoding automatically when it increases total archive size

- **Data Fidelity**
  - [x] Exact lossless sequence, quality, and ID restoration for eligible inputs when those fields are preserved (record order may change with stripped order)
  - [x] Consistent quality binning (ordinary quality handling covers all bases; evaluated paired outputs matched DNA mode)
  - [x] Support ID/quality stripping without transform-specific side streams (stripped fields are intentionally not recoverable)
  - [x] Preserve grouped association through shared ordering (synthetic four-lane recovery checked on memory and disk routes)
  - [x] Preserve lowercase bases through the general long-read fallback (specialized short-read encoding is bypassed)
  - [x] Preserve input text formatting when read order is kept (mixed line endings, FASTQ `+` lines, missing final newline, trailing blank line)

- **Safety and Compatibility**
  - [ ] **Partial:** Bounds checking and malformed-metadata rejection (truncated escape payloads, decoded base-count mismatches, trailing packed bytes, and invalid metadata escape bases are rejected; noncanonical escape-marker values and unused padding bits are not fully validated)
  - [x] Backward-compatible decoding and versioned format changes (older metadata defaults to C-escape packing when the escape-base field is absent; creator/parameter versions are checked)
  - [x] CLI and streaming-reader support (shared packed-sequence decoder; dedicated sc-bisulfite streaming coverage remains limited)
  - [x] Preserve supplied cross-lane association without relying on unique or preserved IDs (new grouped archives use shared ordering, not ID-based input realignment; affected legacy archives require recoverable IDs)
  - [ ] Exhaustive malformed-archive/fuzz coverage for sc-bisulfite packing
  - [ ] Comprehensive sc-bisulfite-specific historical format/layout/quality compatibility matrix

- **Resource Usage**
  - [x] Resource guardrails (strict tracked-heap budget and thread-stack reservation; Spring-owned archive/workspace writes, including pthash external-memory spills, check live free space and preserve a reserve of 1% of filesystem capacity, clamped to 16 MiB–1 GiB; estimates remain advisory, while OS/runtime memory and concurrent external disk use are outside the guarantee)
  - [x] Fully in-memory operation on the memory route, including grouped shared-order processing (compression intermediates stay in RAM; final archive output is written to disk)
  - [x] Chunked processing and parallelism (standard reorder/encoder shards and parallel packed-chunk processing)
  - [N/A] Stripped-region side-stream permutation (there are no transform-specific tail/prefix side streams to permute)
  - [x] Known raw packing costs (a full quintet costs one byte without escapes or three bytes with an escape; a final partial group costs three bytes)
  - [ ] Exact escape-rate-specific resource model
  - [x] Cooperative cancellation checks in shared sequence packing every 4096 bases; blocking operations and overall response time remain unbounded
  - [x] Failure cleanup (shared workflow exception paths clean disk workspaces)
  - [REJECT] Comprehensive peak-memory/disk profiling across depletion, barcode layouts, sizes, and thread counts

- **Effectiveness and Validation**
  - [ ] Demonstrated total archive-size improvement, including escape overhead (the evaluated DNA, bulk-bisulfite, and sc-bisulfite archives had equal sizes)
  - [x] Compression/decompression throughput measurements (single-run fixture sample below; not a representative benchmark suite)
  - [ ] **Partial:** Transform usage metrics (archive metadata records ternary configuration and escape base; preview does not expose them, and per-group escape rates or actual packing savings are not reported)
  - [N/A] Bases removed (the transform changes representation, not sequence length)
  - [x] Round-trip coverage for evaluated modes and edge cases (mixed paired reads, retained C/G, N-containing reads, both orders/routes, short FASTA, binned qualities, and synthetic grouped members)
  - [x] Unit coverage for inherited bisulfite detection and depletion selection
  - [x] Historical sc-bisulfite archive fixtures included in the preceding compatibility-suite pass
  - [ ] Comprehensive assay-specific validation matrix (dedicated streaming, cancellation, malformed streams, and all quality/format/layout combinations are not covered)
  - [ ] Representative compression benchmark across depletion rates, cell/barcode layouts, sizes, routes, quality/strip modes, and thread counts
  - [ ] Demonstrated cell-specific compression benefit beyond the shared bulk-bisulfite representation

### Evaluation Evidence

- Inspected [sc-bisulfite policy](../../deprecated/assays/assay_sc_bisulfite.cpp) and its [intentional barcode-prefix omission](../../deprecated/assays/assay_sc_bisulfite.h), [shared alphabet selection](../../deprecated/assays/assay_bisulfite.cpp), [workflow activation](../../src/compression/workflow/compression_workflow.cpp), [dictionary masking](../../src/compression/bitset_dictionary.h), [distance masking](../../src/common/hamming_bitset.h), [ternary packing](../../src/encode/encoder.cpp), [packed decoding](../../src/decompression/decompress_archive_io.cpp), and [metadata compatibility](../../src/common/params.cpp).
- Focused [bisulfite/depletion/ternary assay unit cases](../../deprecated/tests/assay_unit_tests.cpp) passed 18 cases / 61 assertions. The [mixed paired bisulfite integration case](../../deprecated/tests/assay_integration_tests.cpp), which tests both `bisulfite` and `sc-bisulfite`, both ordering modes, retained bases, and N-containing reads, passed 1 case / 140,082 assertions. Both runners used `OMP_NUM_THREADS=2`.
- The preceding `integration_compat` run passed; its [historical archive cases](../../tests/data/compat/README.md) include `sc_bisulfite_pe_fastq.sp` from fixture 13.
- Verified an exact SHA-256 round trip for a two-record short FASTA input containing ordinary and N-containing sequences with `sc-bisulfite`.
- Compared the first 5,000 fragments of [fixture_13_R1.fastq.gz](../../tests/data/fixture_13_R1.fastq.gz) and [fixture_13_R2.fastq.gz](../../tests/data/fixture_13_R2.fastq.gz). Inputs were expanded to FASTQ; each run used forced memory routing, two threads, preserved order, and the default compression level. Both decoded mates matched their samples' SHA-256.
- Parsed `cp.bin` using the existing [archive-spec cursor/core reader](../../tools/dev/check_archive_spec.py): both specialized archives had ternary packing enabled, C selected for both mates, and C as the escape base; DNA had ternary packing disabled. Preview confirmed sc-bisulfite selection with barcode, tail, adapter, index-suffix, and legacy barcode-sort transforms inactive.

| Selected assay | Archive bytes | Compression seconds | Decompression seconds |
| --- | ---: | ---: | ---: |
| DNA | 435,712 | 1.995 | 0.416 |
| Bisulfite | 435,712 | 2.164 | 0.717 |
| sc-Bisulfite | 435,712 | 3.045 | 0.521 |

- Supplemental paired `-q ill_bin` decoded outputs matched DNA mode by SHA-256.
- Synthetic grouped validation reused sampled R1 as R3 and generated an eight-base I1 from each R1 prefix, preserving the corresponding ID and quality prefix. All 5,000 four-lane fragment records recovered in original order on the memory route and with shared association after order-stripped disk compression. This validates mechanics, not a real biological grouped layout or its compression effectiveness.

All three complete archives had equal sizes on this sample. These are single-run timings, not evidence of a general throughput difference. sc-bisulfite currently shares bulk bisulfite's matching and packing rather than adding a dedicated cell-aware compression workflow; no adaptive archive-size fallback enforces a benefit.

## DNA

- **Input Eligibility**
  - [x] FASTQ
  - [x] FASTA (qualities are not stored)
  - [x] Single-end reads
  - [x] Paired-end reads (both primary mates must use the same input format)
  - [x] Order preservation
  - [x] Stripped order (paired association is retained)
  - [x] Memory route
  - [x] Disk route
  - [x] Any confidence level once DNA is selected
  - [x] Short-read mode
  - [x] Long-read mode (separate general block-compression path)
  - [x] Grouped R3/index members (ordinary compression with shared primary ordering)
  - [x] Gzipped input (streaming decompression without staging the complete plain input)
  - [x] Single-cell-derived input through the ordinary workflow (no distinct `sc-dna` mode)

- **Transform Eligibility**
  - [x] Exact matching patterns (short-read seed-window dictionaries and overlap matching)
  - [x] Mismatch-tolerant short-read matching (original mismatches retained for reconstruction)
  - [x] Whole-read matching patterns and homopolymers (no motif-stripping residual requirement)
  - [x] Reads containing `N` (ordinary N-read/unaligned handling)
  - [x] Internal and leading sequence similarities (overlap matching is not restricted to terminal motifs)
  - [x] Variable read lengths (stored lengths and separate long-mode handling)
  - [N/A] Nonempty residual sequence after stripping (no motif/prefix stripping)
  - [N/A] Minimum removable-pattern length
  - [N/A] Interrupted removable motifs
  - [N/A] Assay-specific adapter, tail, or barcode-prefix removal
  - [REJECT] Overlap/contig matching for long-mode records (not implemented; would require a long-read-specific algorithm, not reuse of the fixed-size short-read matcher)

- **Sequence Compression**
  - [x] Reorder short reads into overlap groups using forward/reverse-complement comparisons
  - [x] Build contigs and attempt to absorb remaining singleton reads
  - [x] Store aligned reads using contig sequence, positions, orientations, lengths, and mismatch information
  - [x] Retain unaligned/singleton and N-read payloads through the ordinary reconstruction path
  - [x] Pack ordinary short-read contig sequence with two bits per A/C/G/T base (four bases per byte, with a final partial byte)
  - [x] Compress sequence and alignment-related payloads with libbsc
  - [x] Compress long-mode sequence blocks directly with libbsc, storing per-read lengths rather than building short-read contigs
  - [REJECT] Reference-based sequence encoding (the general pipeline builds its own contigs; reference evidence is used for assay detection)
  - [N/A] Bisulfite conversion-aware dictionary matching or ternary packing under explicit DNA selection (these belong to the bisulfite workflows)
  - [REJECT] Dedicated fragment, methylation, transcript, barcode, or UMI encoding
  - [ ] Dedicated long-mode overlap/contig encoding (not implemented; long mode currently compresses sequence blocks directly)

- **Metadata and Quality Storage**
  - [x] Store input format, read counts/lengths, paired-ID information, order settings, and archive creator/parameter versions
  - [x] Separate sequence, quality, and ID encoding
  - [x] Ordinary ID codec and compressed quality blocks
  - [x] Store paired ID-pattern information to avoid redundant mate IDs when the pattern matches
  - [x] Configurable quality binning through the general quality pipeline
  - [x] Omit quality storage for FASTA or stripped qualities
  - [x] Omit preserved ID storage when IDs are stripped
  - [x] Store sequence, quality, and ID integrity digests in current archive metadata
  - [x] Retain FASTA layout information through the general formatting path
  - [N/A] Dedicated stripped-region side-stream members
  - [N/A] Sparse per-read stripping metadata
  - [N/A] Transformed-region quality extraction

- **Ordering and Reconstruction**
  - [x] Restore input order when requested
  - [x] Keep sequence, quality, and ID records aligned when order is stripped
  - [x] Reconstruct short reads from contigs, positions, orientations, lengths, and original mismatch data
  - [x] Reconstruct singleton/N-read records through the ordinary unaligned path
  - [x] Restore long-mode records from compressed sequence, length, quality, and ID blocks
  - [x] Preserve paired association
  - [x] Keep grouped R3/index records aligned through the shared primary permutation
  - [N/A] Restore stripped-region bases or qualities
  - [N/A] Reconstruct sc-RNA-style stripped index-ID suffixes under explicit DNA selection (DNA does not strip these suffixes; ordinary ID reconstruction preserves them)

- **Activation and Composition**
  - [x] Explicit assay selection (`-y dna` bypasses specialized assay transforms)
  - [x] Automatic selection when specialty evidence does not establish another workflow
  - [x] General short/long mode selection based on read properties, independent of the selected assay label
  - [x] Record selected assay and confidence in metadata/preview
  - [x] Safe composition with ordinary quality, ID, paired-end, and grouped-order settings
  - [x] Treat weak/conflicting specialty evidence through the automatic detector's fallback policy
  - [N/A] Separate `sc-dna` assay promotion (not a supported label; single-cell-derived DNA uses the ordinary DNA workflow)
  - [N/A] Other assays' specialized transforms under explicit DNA selection (patterns alone do not enable RNA, ATAC, bisulfite, or barcode/index transforms)
  - [REJECT] Adaptive archive-size comparison against specialized assays before automatic selection

- **Data Fidelity**
  - [x] Exact lossless sequence, quality, and ID restoration for eligible inputs when those fields are preserved (record order may change with stripped order)
  - [x] Retain original mismatches and N-containing sequences
  - [x] Consistent quality binning through the ordinary quality pipeline
  - [x] User-controlled lossy quality and strip modes
  - [x] Preserve lowercase/non-ACGTN input through the general long-mode fallback
  - [x] Preserve grouped association through shared ordering
  - [x] Preserve input text formatting when read order is kept (mixed line endings, FASTQ `+` lines, missing final newline, trailing blank line)

- **Safety and Compatibility**
  - [x] Bounds checking and malformed-metadata rejection (length limits, ID-block counts and reference bounds, truncated cursor reads, noise lines and metadata groups, invalid short-read flags and orientations, malformed text-format exception records, packed base-count mismatches, trailing packed or versioned-metadata bytes, and order-stream inconsistencies are checked; this is not exhaustive malformed-archive coverage)
  - [x] Backward-compatible decoding and versioned format changes (historical DNA cases are included in the compatibility manifest; creator/parameter versions are checked)
  - [x] CLI and streaming-reader support through the general reconstruction pipeline
  - [x] Preserve supplied cross-lane association without relying on unique or preserved IDs (new grouped archives use shared ordering, not ID-based input realignment; affected legacy archives require recoverable IDs)
  - [x] Broad malformed-archive fuzz seeds across short/long, FASTQ/FASTA, single/paired, ordered/unordered, and grouped paired-end DNA layouts, plus representative legacy/current archives (not exhaustive coverage of every malformed archive)
  - [x] CLI cancellation watchdog across assay workflows (cooperative checks plus forced process exit after 850 ms from watchdog observation; OS scheduling can defer exit, and forced exit skips cleanup and may leave partial outputs)

- **Resource Usage**
  - [x] Resource guardrails (strict tracked-heap budget and thread-stack reservation; Spring-owned archive/workspace writes, including pthash external-memory spills, check live free space and preserve a reserve of 1% of filesystem capacity, clamped to 16 MiB–1 GiB; estimates remain advisory, while OS/runtime memory and concurrent external disk use are outside the guarantee)
  - [x] Fully in-memory operation on the memory route, including grouped shared-order processing (compression intermediates stay in RAM; final archive output is written to disk)
  - [x] Chunked processing and parallelism (parallel preprocessing, short-read reorder/encoder shards, and compressed output blocks)
  - [N/A] Assay-specific tail/prefix side-stream permutation (DNA has no such side streams to permute)
  - [REJECT] Fully streaming constant-memory short-read compression (read dictionaries, ordering structures, and accumulated artifacts require additional storage)
  - [REJECT] Exact peak-resource prediction across read lengths, overlap/singleton rates, and grouped layouts
  - [x] Cooperative cancellation checks between parallel work items, every 256 input records, every 4096 bases during sequence packing, every 4096 records during side-stream permutation, and at workflow stages; the CLI watchdog force-exits 850 ms after observing cancellation, but OS scheduling and blocking calls prevent a universal response-time bound, and forced exit skips cleanup
  - [x] Failure cleanup (shared exception paths clean disk workspaces)
  - [REJECT] Comprehensive peak-memory/disk profiling across all routes and thread counts

- **Effectiveness and Validation**
  - [x] Demonstrated total archive-size reduction on evaluated paired-short and long-mode samples
  - [REJECT] Guaranteed smaller archive for every input (the tiny single-end sample grew because complete archive overhead outweighed payload savings)
  - [x] Compression/decompression throughput measurements (single-run samples below; not a representative benchmark suite)
  - [REJECT] **Partial:** Compression usage metrics (counts, archive properties, and debug/progress information exist; no comprehensive per-stage net-savings report)
  - [N/A] Bases removed by an assay-specific transform
  - [x] Round-trip coverage for evaluated short/long modes, single/paired input, FASTA/FASTQ, gzip input/output, and grouped layouts
  - [x] Unit coverage for reorder behavior, encoding/order consistency, and packed decoding bounds
  - [x] Explicit versus automatic DNA selection checked on the same paired-short sample
  - [x] Paired order-stripped disk recovery checked with exact paired-record comparison
  - [x] Historical DNA FASTQ/FASTA cases included in the preceding compatibility-suite pass
  - [x] Constrained pairwise integration matrix across FASTQ/FASTA, lossless/binned/binary/quality-stripped/order-stripped modes, memory/disk/automatic routes, short/long reads, and single/paired/five-lane grouped layouts
  - [REJECT] Representative benchmark matrix across coverage, read lengths, overlap rates, routes, quality settings, and thread counts
  - [REJECT] Automatic fallback to a smaller raw/general-purpose representation when complete archive compression is ineffective

### Evaluation Evidence

- Inspected [workflow and input setup](../../src/compression/workflow/compression_workflow.cpp), [preprocessing and long-mode blocks](../../src/preprocess/input_preparation.cpp), [short-read reordering](../../src/reorder/read_reordering_impl.h), [overlap/contig and singleton encoding](../../src/encode/encoder_impl.h), [sequence packing](../../src/encode/encoder.cpp), [alignment-stream output](../../src/reorder/stream_reordering.cpp), [quality/ID reordering](../../src/reorder/quality_id_reordering.cpp), and [automatic selection](../../deprecated/assays/assay_detector.cpp).
- Passed `unit_reorder`, `unit_encoder`, `unit_decompress_archive_io`, and `smoke_roundtrip` with `OMP_NUM_THREADS=2`. The [round-trip smoke cases](../../tests/smoke/roundtrip_smoke_tests.cpp) cover single/paired FASTQ, legacy FASTA-style fixtures, long-mode input, grouped R3/I1/I2, and gzip input/output.
- The preceding `integration_compat` run passed; its [historical archive cases](../../tests/data/compat/README.md) include single/paired DNA FASTQ and single-end DNA FASTA.
- The [pairwise assay integration matrix](../../deprecated/tests/assay_integration_tests.cpp) covers all valid pairs across format, quality/strip mode, route, length class, and layout; FASTA is constrained to lossless mode.
- Benchmarked [fixture_4.fastq](../../tests/data/fixture_4.fastq) alone and paired with [fixture_8.fastq](../../tests/data/fixture_8.fastq), plus the first 5,000 records of [fixture_1.fastq](../../tests/data/fixture_1.fastq), normalized to LF for that extracted sample. Each run used forced memory routing, two threads, preserved order, and the default compression level. All decoded lanes matched their inputs' SHA-256.
- Parsed `cp.bin` using the existing [archive-spec reader](../../tools/dev/check_archive_spec.py): all cases selected DNA; the extracted variable-length fixture used long mode with a maximum sampled read length of 729, while the short fixtures used short mode with a maximum read length of 100. The long fixture's biological assay/source is undocumented, so it measures the general long-mode path rather than a verified DNA library.

| Input layout/mode | Records or fragments | Selected option | Input bytes | Archive bytes | Compression seconds | Decompression seconds |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| Single-end short | 100 | `dna` | 21,726 | 34,304 | 1.459 | 0.193 |
| Paired-end short | 100 | `dna` | 43,618 | 41,472 | 1.678 | 0.407 |
| Paired-end short | 100 | `auto` -> DNA | 43,618 | 41,472 | 1.428 | 0.306 |
| Single-end long | 5,000 | `dna` | 2,815,777 | 820,736 | 1.935 | 0.409 |

- Supplemental validation: all 100 paired-short FASTQ fragment records recovered with their association after explicit DNA compression using stripped order and the disk route.
- Also verified an exact SHA-256 round trip for two standard `>`-header FASTA records, including an N-containing sequence, under explicit DNA selection.

The tiny single-end archive was larger than its input, while paired-short and long-mode archives were smaller. These are single-run timings and small fixtures, not representative throughput or compression-ratio claims. Matching sizes for explicit and automatic DNA selection on one sample do not guarantee identical archive bytes or decisions for other inputs.
