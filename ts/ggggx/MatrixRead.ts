import { GGG, GGGFail, HookArgs, Hooks, Token } from "../ggg/Language"
import { TargetHookCommand, TargetHookValue, TargetResolveNumbers } from "./Target"
import { GXCode, GXCommandNumbers, GXFails, GXNamespace, GXNamespaceArg } from "./GXLanguage"
import { RegionsAdd } from "./Regions"
import { DimOffset, DimSize } from "../ggg/Dim"
import { Matrix } from "../ggggx"
import { ceil, min } from "../common/math"

export type MatrixReadCodeOptions = {
  header?: boolean,   // emit the replayable G30 header (index, name, size, storage)
  data?: boolean,     // emit G20 data lines; false = header only (as G1 lists)
  encoding?: string,
  region?: number[],
  regions?: number[][],
  chunk?: number,
}
  
// G20 reads P as a component-first coordinate and fills the box from there to
// the end of every axis, wrapping each axis back to its own P (not to 0). So a
// flat run replays as one G20 only while it stays inside that box: from a start
// whose lowest non-zero axis is j, up to the next boundary of axis j + 1. These
// split a flat [start, end) run into such pieces -- one for 1-D buffers, at most
// one per axis otherwise.
export function *ReplayPieces( dim: number[], start: number, end: number ): Generator<[ number, number ]> {
  const total = DimSize( dim )
  let pos = start
  while ( pos < end ) {
    let rest = pos
    let stride = 1
    let span = total
    for ( let axis = 0; axis < dim.length; axis++ ) {
      const size = dim[axis] || 1
      if ( rest % size ) {
        span = stride * size
        break
      }
      rest = Math.floor( rest / size )
      stride *= size
    }
    const pieceEnd = min( end, ( Math.floor( pos / span ) + 1 ) * span )
    yield [ pos, pieceEnd ]
    pos = pieceEnd
  }
}

// The coordinate G20 needs to start writing at flat offset `pos`, without its
// trailing zero axes: P5 on a 1-D buffer, P1,2 on a 2-D one, P0 for the origin.
export function ReplayCoord( dim: number[], pos: number ): number[] {
  const coord: number[] = []
  for ( let axis = 0; axis < dim.length; axis++ ) {
    const size = dim[axis] || 1
    coord.push( axis === dim.length - 1 ? pos : pos % size )
    pos = Math.floor( pos / size )
  }
  while ( coord.length > 1 && coord[ coord.length - 1 ] === 0 ) coord.pop()
  return coord.length ? coord : [ 0 ]
}

export function MatrixReadForNamespace( namespace?: GXNamespaceArg ) {
  if ( "string" === typeof namespace ) {
    namespace = { code: namespace }
  }
  namespace = namespace || GXNamespace

  const { MatrixInit, MatrixWrite } = namespace.index || GXCommandNumbers

  function commandName( command: number ) {
    return (namespace.code || GXCode)+command
  }

  function *MatrixReadCode( matrix:Matrix, options: MatrixReadCodeOptions = {} ) : Generator<Token> {
    let { 
      header = true,
      data = true,
      encoding = "",
      region = null,
      regions = null,
      chunk = 128,
    }= options
    
    const { name = "", index = -1, dim, storage } = matrix
    encoding = encoding || storage.encoding 

    if ( header ) {
      if ( MatrixInit ) {
        // An unnamed buffer gets no L: L"" would assign an empty name.
        yield { command: commandName( MatrixInit ), args: [
          { code: GGG.Register, data: index },
          ...( name ? [ { code: GGG.Alias, data: name } ] : [] ),
          { code: GGG.Size, data: dim },
          { code: GGG.Storage, data: storage.name },
        ] }
      }

      if ( !data ) return

      if ( !regions  && !region ) {
        region = [ 0, DimSize( dim ) ]
      }
    }

    if ( region && region.length ) {
      const [ start, end ] = region
      const size = end - start
      const chunkCount = ceil( size / chunk )
      for ( let chunkIndex = 0; chunkIndex < chunkCount; chunkIndex++ ) {
        const chunkStart = start + chunkIndex * chunk
        const chunkEnd = Math.min( chunkStart + chunk, end )
        for ( const [ pieceStart, pieceEnd ] of ReplayPieces( dim, chunkStart, chunkEnd ) ) {
          const data = matrix.read( pieceStart, new Array( pieceEnd - pieceStart ) ) as number[]
          if ( MatrixWrite ) {
            yield {
              command: commandName( MatrixWrite ),
              args: [
                { code: GGG.Register, data: index },
                // No operator emitted: a read replay is always a "set", and an
                // omitted Q defaults to set on write. Keeps the G10 return terse
                // and byte-aligned with the C++ peer (G20 R# P# V...).
                { code: GGG.Offset, data: ReplayCoord( dim, pieceStart ) },
                {
                  // V is the canonical values slot; the representation is carried
                  // separately in `encoding`. A G10 response is a replayable G20.
                  code: GGG.Value,
                  data,
                  encoding
                },
              ]
            }
          }
        }
      }
    }

    if ( regions && regions.length ) {
      for ( const region of regions ) {
        yield* MatrixReadCode( matrix, { header: false, encoding, region, chunk } )
      }
    } 

  }

  function MatrixReadHookCommand( arg:HookArgs ) {
    const { state } = arg
    TargetHookCommand( arg, {} )
  }

  function MatrixReadHookValue( arg:HookArgs ) {
    const { code, state, value, machine } = arg
    const limits = machine.state.ggggxLimits
    TargetHookValue( arg )
  }

  function MatrixReadHookEnd( arg:HookArgs) {
    const { machine, state } = arg
    const { buffer } = TargetResolveNumbers( arg )

    if ( !buffer )
      return machine.outputFail( GGGFail.BufferNotFound, GXFails.BufferNotFound )

    // Encoding is a representation concern, defaulted from the buffer's storage
    // (the C++ peer needs none); it never gates locating the buffer.
    const encoding = state.encoding || ( buffer.storage && buffer.storage.encoding )

    // Region defaults mirror the C++ MatrixRead: start at the requested offset
    // (P), span the rest of the buffer unless an explicit count (S) was given.
    const total = DimSize( buffer.dim )
    let start = state.offset?.[0] || 0
    if ( start < 0 || start > total ) start = 0
    let count = state.dim?.[0]
    if ( count === undefined || count === null ) count = total - start
    if ( count > total - start ) count = total - start

    for ( const line of MatrixReadCode( buffer, { header: false, encoding, region: [ start, start + count ] } ) ) {
      machine.output( { ...line, eol: true } )
    }

    machine.outputOk()
  }

  const MatrixReadHooks = {
    [Hooks.Command]: MatrixReadHookCommand,
    [Hooks.Value]: MatrixReadHookValue,
    [Hooks.End]: MatrixReadHookEnd,
  }

  return { MatrixReadCode, MatrixReadHooks }
}

const { MatrixReadCode, MatrixReadHooks } = MatrixReadForNamespace()
export { MatrixReadCode, MatrixReadHooks }