# GridFurl v1 byte format

This document defines the draft format produced by GridFurl 0.1.0. File extension `.gfz`. One file contains one regular array of IEEE 754 binary32 samples. Names, geographic coordinates, timestamps, units and interpretation of missing samples belong in an application manifest. The file is independent of all prior experimental containers.

## Conventions

* Multi-byte integers and binary32 words are little-endian. Offsets are in bytes from the start of the file. Ranges use an exclusive end.
* A `var` is an unsigned base-128 integer, low groups first, with a high continuation bit. Use one to three bytes and the shortest possible encoding. A trailing zero group is invalid except for the single byte zero.
* CRC32C uses the reflected polynomial `0x82f63b78`, all-ones initialization and final XOR. The empty string gives zero and ASCII `123456789` gives `0xe3069283`. It detects accidental damage. It provides no authentication.
* Grid indices are zero based. Normalize the rank by prepending ones. A vector has shape `[1,1,T]` and a matrix has shape `[1,X,T]`. The last axis is contiguous. The formula for a flat index is `(y*X+x)*T+t`. The axis names carry no physical meaning.
* All dimensions are positive. Each tile side is in 1…256 and the volume is at most 65,536. Unused leading dimensions of the tile are one. Partial boundary tiles use their actual extents without padding. Use wide integers for products and validate limits before allocating or indexing.

## Fixed header

| Byte | Length | Value |
|---:|---:|---|
| 0 | 8 | ASCII `GridFurl` |
| 8 | 1 | Version 1 |
| 9 | 1 | Rank 1, 2 or 3 |
| 10 | 1 | Number of probability models M, 0…16 |
| 11 | 1 | Reserved, zero |
| 12 | 12 | Three u32 dimensions Y, X, T |
| 24 | 3 | Three u8 nominal tile sides minus one |
| 27 | 1 | Reserved, zero |
| 28 | 4 | Finite nonnegative maximum absolute error, binary32 |
| 32 | 4 | Tile count N, u32 |
| 36 | 4 | Index length I, u32, including the fixed header |
| 40 | 8 | Total file length F, u64 |
| 48 | 8 | Reserved, zero |
| 56 | 4 | CRC32C of bytes `[64,I)` |
| 60 | 4 | CRC32C of bytes `[0,60)` |

Compute `ny,nx,nt` by ceiling division of the shape by the nominal tile sides. Require `N = ny*nx*nt ≤ 2^27`. The identifier for tile coordinates `(a,b,c)` is `(a*nx+b)*nt+c`. The actual tile shape in each dimension is the smaller of the nominal side and the remaining length from the tile origin.

When the error field is zero, every reconstructed word must be identical to the input. This includes the sign of zero, infinities and NaN payloads. A positive bound permits finite values to change within that absolute tolerance. Nonfinite inputs retain their bits. The source is required to audit that promise. A checksum alone cannot certify it.

## Directory and model region

P is `ceil(N/256)`. The directory ends at `D = 64 + 8*P + 8*N`.

| Offset | Count | Record |
|---:|---:|---|
| 64 | P | Absolute u64 offset of the first payload of each page |
| 64 + 8P | N | u32 cumulative payload end within the page, followed by u32 CRC32C of this tile's payload |
| D | M | Variable-length probability models |
| I | N | Independent payloads in increasing tile ID order |

For tile `i`, add the page base at `i/256` to the preceding cumulative end, or to zero at a page boundary. This is the start. Add the same base to its cumulative end to obtain the exclusive end. Require contiguous offsets from I to F. A payload length may be zero and cannot exceed `1 + 4 * actual_volume`. The writer falls back to raw tiles if necessary to keep the whole file at most `D + N + 4*Y*X*T` bytes. A reader must check `D ≤ I ≤ D + 6048*M` and `I ≤ F ≤ I + N + 4*Y*X*T` along with all offsets, checksums and record lengths.

Each model has four contexts in order 0 through 3. Each context is a sparse list of `(skip:var, frequency:var)` pairs. Start the symbol cursor at zero. Add `skip`, assign the positive frequency to that symbol and advance one more symbol. All omitted frequencies are zero. A symbol ID belongs to 0…377. Finish a context exactly when the sum reaches 2048. The last model must finish at byte I. Derivation of the decoding table is given below.

A random reader needs the prefix `[0,I)` and the requested payload only. For HTTP byte ranges, serve the exact stored bytes under a stable URL. Dynamic compression of `.gfz` would change the representation to which byte ranges apply.

## Payload types

An empty payload is all positive zero. Otherwise read a u8 tag.

| Tag | Layout after the tag |
|---:|---|
| 0 | Raw binary32 words in local C order |
| 1 | A single binary32 word repeated throughout the tile |
| 2 | Bias and unit as two binary32 values, a band directory and an entropy stream |
| 3 | Two word-plane band records and an entropy stream |
| 6 | As tag 2, with a patch section immediately after the unit |
| 10 | Exact integer grid with a binary32 integer center and divisor, a band directory and an entropy stream |
| 14 | As tag 10, with a patch section immediately after the divisor |

Reject all other tags. Tags 2 and 6 require a positive file error, a finite bias and a finite positive unit. Tags 10 and 14 require a zero file error. Both center and divisor must be integral binary32 numbers. The center has magnitude at most 16,777,216 and the divisor must be in 1…16,777,216. Tag 3 is permitted at any file error. Each tile uses one entropy stream even when many bands are present.

### Literal patches

For tags 6 and 14 read the nonzero byte length of the section as a `var` and reserve exactly those bytes. Apply the patches after normal reconstruction. Initialize `previous_end = 0` and `word = 0`. Until the section ends, read a `key:var`.

1. The patch start is `previous_end + (key >> 2)`.
2. When bit 0 is set, read a positive `extra:var` and use length `extra+1`. Otherwise the length is one.
3. When bit 1 is set, replace `word` with the next u32. Otherwise reuse the previous word.
4. Write those exact bits to the specified consecutive local samples. Advance `previous_end` to the exclusive end.

Runs cannot overlap or go beyond the actual tile. They may cross row boundaries. This handles missing spans, zero rows and isolated float literals under one rule.

## Band directory

Let H denote this band's coefficient count. In tag 3, both bands have H equal to the tile volume, axis 3 and gain 1. Their coefficients are the low and then high 16 bits of every binary32 word. Recombine as unsigned words after reversing the filters.

In tags 2, 6, 10 and 14 the schedule below determines H. Read records until all samples have been visited, at most 25 records. A record begins with two bytes.

| Byte | Bits | Meaning |
|---|---|---|
| 0 | 7…6 | Axis, 0 = Y, 1 = X, 2 = T, 3 = initial corners |
| 0 | 5 | Count continuation flag |
| 0 | 4…0 | Gain minus one, so gain is 1…32 |
| 1 | 7…6 | Low two bits of the count key |
| 1 | 5…4 | Filter ID |
| 1 | 3…0 | Model ID |

Initialize the count key from its two low bits. When continuation is set, add `4*(1+var())`. Reject a key above H. Key zero means H events. Any other key means `key-1` events. Thus fully populated bands and bands with 0, 1 or 2 events typically need only two bytes. A zero-event band requires model and filter IDs zero. Otherwise require a model ID below M.
### Refinement schedule

For each axis of length m, its physical end is e = m − 1. Start with stride s equal to the smallest power of two at least `max(1,e)`. The known coordinates are multiples of s strictly below e plus e itself. There is only coordinate zero when m is one.

The first record must use axis 3. Its extent is the Cartesian product of these initial coordinates and its predictor is zero. All later records must use an axis with current stride larger than one. Halve that stride to w. Insert positions `w, 3w, 5w, …` strictly below the physical end. The other axes use all their currently known coordinates. The three resulting lengths form this band's extent and their product is H. Visit the Cartesian product in increasing Y, X, T order, with T changing fastest. Add the newly reconstructed coordinates to the known set. Stop once the entire tile is filled.

For an insertion at position i and new stride w on a particular line, let L be the value at `i-w` and R the value at `min(i+w,e)`. Predict in signed integer arithmetic in this order.

1. If `i+w > e`, predict `L + truncTowardZero((R-L)*w / (w+e-i))`.
2. If `i ≥ 3w` and `i+3w ≤ e`, let A and B be the known values at `i-3w` and `i+3w`. Predict `roundEven((9*(L+R)-A-B)/16)`.
3. Otherwise predict `roundEven((L+R)/2)`.

`roundEven` rounds to the nearest integer and favors the even integer on a tie, including for negative inputs. Reconstruct each stored grid value as `wrap16(predictor + gain * coefficient)`. Here `wrap16` retains the low 16 bits and interprets them as a two's complement signed integer.

For tags 2 and 6, multiply the grid value by the tile unit, round to binary32, add the bias, then round to binary32 again. Do not contract the two operations into a fused multiply-add.

For tags 10 and 14, add the grid value to the center, round to binary32, divide by the divisor, then round to binary32 again. Division by the divisor can round differently from multiplication by its rounded reciprocal. The writer checks every sample by comparing the reconstructed bit pattern to the source. For example, a series originally formed by dividing integer observations by 20 can use the original integer lattice directly. The choice of denominator is local to the tile.

In both cases use round-to-nearest with ties to even and preserve subnormals. Apply any literal patches last.

## Entropy stream

Four seed bytes follow the band directory. The first u16 contains the low 11 bits of state 0 and the initial bit offset in the high five bits. The second u16 contains state 1. Require both states below 2048, initial offset below eight and all skipped low padding bits zero. The remainder of the tile is the bitstream. Consume low bits first within each byte. Reading k bits returns an unsigned integer with the earliest bit as its least significant bit. Reading zero bits returns zero.

### Building a table

Each context is a table of 2,048 entries. Walk its nonzero symbol frequencies in increasing symbol order. Let F be a frequency and S the sum of the frequencies before this symbol in this context. For each j from zero through F−1, install the following entry.

```text
slot  = ((S + j) * 1283) mod 2048
x     = F + j
k     = 11 - floor(log2(x))
base  = (x << k) - 2048
entry = (symbol, k, base)
```

The odd multiplier permutes the slots. Each context is populated exactly once per slot.

### Decoding one band

Start with H zero coefficients. Reset context, previous sign and output cursor to zero at **each band**. Preserve both entropy states and the bit cursor across all bands in the tile. For event j, starting from zero in each band, use lane `j mod 2`. The context comes from the previous event even if that used the other lane.

1. Look up the entry for the band's model, current context and the selected lane's state. Set that state to `base + read(k)`.
2. Split the symbol into `g = floor(symbol/21)` and `v = symbol mod 21`.
3. For g below four the gap equals g. Otherwise let `a = g-2` and read `gap = (1 << a) + read(a)`.
4. For v below eight the relative-value code z equals v. Otherwise let `b = v-5` and read `z = (1 << b) + read(b)`.
5. Set the next context from the relative code. For z below two, choose 1 if `gap + z ≥ 2`, otherwise 0. For z from two through five use 2. For z at least six use 3.
6. Compute `sign = (z & 1) XOR previous_sign` and update previous sign. Magnitude is `1 + floor(z/2)`. Skip gap zeros from the current output cursor. Write the magnitude with a negative sign if sign equals one, using `wrap16`. Advance past that value. Reject an event outside the band.

After its declared event count, remaining coefficients stay zero. Reverse the optional filter along the **flattened band**, without resetting at row boundaries.

| Filter | Action |
|---:|---|
| 0 | Identity |
| 1 | Lag 1 |
| 2 | Lag equal to band T extent |
| 3 | Lag equal to band X extent times band T extent |

For a lag q, update `c[i] = wrap16(c[i] + c[i-q])` in increasing order from i = q to H−1. After the last band require both lane states to be zero and every bit to be consumed. Reject out-of-range reads or trailing bytes.

## Writer freedom and validation

Tile sizes, model estimation, band ordering within the schedule, bias, unit, gains, filters and admissible integer selection are encoder choices. There is no speed-profile flag, external dictionary, trained weight file or secondary compression dependency. Any writer must verify the reconstruction against its exact binary32 source. The reference writer falls back to literal patches, word planes or raw storage when the error check would otherwise fail.

The reference decoder is shared by native builds and the browser. The container checks are in [file.hpp](../src/file.hpp), integer reconstruction is in [grid.hpp](../src/grid.hpp) and the entropy state transitions are in [ans.hpp](../src/ans.hpp). See also the small [interoperability fixtures](../tests/vectors.json).
