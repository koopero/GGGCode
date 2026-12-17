import { min, max } from "../common/math"

export type Region = [number, number] // [start, end), end exclusive

// Insert `add` into a sorted list of disjoint [start, end) regions, merging
// every region it overlaps or touches. Yields the new sorted, disjoint list.
export function *RegionsAddGen( add: Region, list: Region[] = [] ): Generator<Region> {
  let [ addStart, addEnd ] = add
  let placed = false

  for ( const region of list ) {
    const [ start, end ] = region
    if ( end < addStart ) {
      yield region
    } else if ( start > addEnd ) {
      if ( !placed ) {
        yield [ addStart, addEnd ]
        placed = true
      }
      yield region
    } else {
      addStart = min( start, addStart )
      addEnd = max( end, addEnd )
    }
  }

  if ( !placed ) yield [ addStart, addEnd ]
}

export function RegionsAdd( add: Region, list: Region[] = [] ) {
  return [ ...RegionsAddGen( add, list ) ]
}

// The parts of `list` inside `window` ([start, end), end exclusive).
export function RegionsClip( list: Region[], window: Region ): Region[] {
  const [ winStart, winEnd ] = window
  const out: Region[] = []
  for ( const [ start, end ] of list ) {
    const s = max( start, winStart )
    const e = min( end, winEnd )
    if ( s < e ) out.push( [ s, e ] )
  }
  return out
}

// The parts of `list` outside `window`.
export function RegionsSubtract( list: Region[], window: Region ): Region[] {
  const [ winStart, winEnd ] = window
  const out: Region[] = []
  for ( const [ start, end ] of list ) {
    if ( end <= winStart || start >= winEnd ) {
      out.push( [ start, end ] )
      continue
    }
    if ( start < winStart ) out.push( [ start, winStart ] )
    if ( end > winEnd ) out.push( [ winEnd, end ] )
  }
  return out
}

// The flat [start, end) runs covering a box of a buffer, in buffer order.
// `offset` and `size` are component-first per-axis lists (P and S). A missing
// offset axis is 0; a missing size axis runs to the end of that axis. The box
// is clipped to the buffer, so an offset past an axis's end gives no runs.
// Rows along axis 0 are runs; consecutive runs that touch are merged, so a box
// spanning whole leading axes comes back as one run.
export function BoxRegions( dim: number[], offset: number[] = [], size: number[] = [] ): Region[] {
  const rank = dim.length
  if ( !rank ) return []
  const lo: number[] = []
  const hi: number[] = []
  for ( let axis = 0; axis < rank; axis++ ) {
    const extent = dim[axis] || 1
    const start = max( 0, offset[axis] || 0 )
    const want = size[axis]
    const end = want === undefined || want === null || isNaN( want )
      ? extent
      : min( extent, start + max( 0, want ) )
    if ( start >= end ) return []
    lo.push( start )
    hi.push( end )
  }

  const strides: number[] = []
  let stride = 1
  for ( let axis = 0; axis < rank; axis++ ) {
    strides.push( stride )
    stride *= dim[axis] || 1
  }

  const out: Region[] = []
  const coord = lo.slice()
  const rowLength = hi[0] - lo[0]
  let more = true
  while ( more ) {
    let flat = 0
    for ( let axis = 0; axis < rank; axis++ ) flat += coord[axis] * strides[axis]
    const last = out[ out.length - 1 ]
    if ( last && last[1] === flat ) last[1] = flat + rowLength
    else out.push( [ flat, flat + rowLength ] )

    let axis = 1
    for ( ; axis < rank; axis++ ) {
      coord[axis]++
      if ( coord[axis] < hi[axis] ) break
      coord[axis] = lo[axis]
    }
    more = axis < rank
  }
  return out
}

// The parts of `list` inside any of `windows` (sorted, disjoint).
export function RegionsClipAll( list: Region[], windows: Region[] ): Region[] {
  const out: Region[] = []
  for ( const window of windows ) out.push( ...RegionsClip( list, window ) )
  return out.sort( ( a, b ) => a[0] - b[0] )
}

// The parts of `list` outside every one of `windows`.
export function RegionsSubtractAll( list: Region[], windows: Region[] ): Region[] {
  let rest = list
  for ( const window of windows ) rest = RegionsSubtract( rest, window )
  return rest
}
