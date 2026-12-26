# libmysofa's SOFA reader, in reAL

`hdf/` and `hrtf/` are the HDF5 and SOFA reading code of [libmysofa](https://github.com/hoene/libmysofa) 1.3.5
(commit 648eed0), under its BSD licence (`LICENSE`), for `hrtf=` with a `.sofa` file (`src/hrtf_sofa.c`). Only the
reader is here: libmysofa's lookup, interpolation, resampling and cache are not used.

What reAL changed or added:
- `inflate.c` (reAL's own) in place of `hdf/gunzip.c`, which needed zlib: `gunzip()` for HDF5's deflate filter.
- `hrtf/config.h` and `hrtf/mysofa_export.h`, which libmysofa's CMake generates.
- `hdf/btree.c`, `treeRead`: a chunk's element count is checked as it is multiplied out (it overflowed `int`).
- `hdf/btree.c`, `treeRead`: a chunk's bytes go to their places a row at a time instead of with two divisions
  per byte (the same places: every array of libmysofa's test files and of 450 damaged copies reads the same); half
  the reading time.
- `hdf/btree.c`, `treeRead`: a chunk longer than what is left of the file is refused before memory is asked for it
  (the size is the file's: up to 4 GB).
- `hdf/btree.c`, `btreeRead` (not called: the name indexes are not needed): its records' size kept within a 32-bit
  `size_t`, and no fewer allocated than the root node holds.
- `hdf/dataobject.c`, `readOHDRHeaderMessageDataLayout`: a chunked dataset is held to the contiguous layout's
  256 MB, as its size goes to `calloc` (it was let up to 4 GB, which a 32-bit `size_t` cuts short).
- `hdf/btree.c`, `treeRead` (now over `nodeRead`): a tree of more than one level is read (more than 64 chunks: the upper
  nodes' children were taken for chunks), its nodes and chunks no more than the dataset can have; a node's entries are
  counted, not read until a key looks like the last.
- `hdf/dataobject.c`, `hdf/reader.h`: the filters a dataset names are kept and undone, shuffle and deflate each only where it
  is there (every chunk was taken as both: a file with deflate alone was read scrambled). Its chunks are read after its
  last message.
- `hdf/dataobject.c`, `readDatatype`: a datatype at most 8 deep in lists and compounds (a damaged file overflowed the
  stack). `readData`: an attribute of at most 4,096 elements (up to 10^24 were gone through). What an attribute held
  when it is refused, and all but the last string of several, are freed (they leaked).
- `hrtf/reader.c`, `getHrtf`: a file refused after its attributes were read frees them too (they leaked).
- `hrtf/reader.c`, `getArray`: a variable a damaged file names twice frees the first one's values and attributes
  (they leaked); the later one is kept, as before.
- Built with `-fwrapv`: the reader counts on `int` arithmetic wrapping.
  Lines changed are marked `reAL:`.
