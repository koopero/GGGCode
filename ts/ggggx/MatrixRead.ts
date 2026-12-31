import { GGG, GGGFail, HookArgs, Hooks, Token } from "../ggg/Language"
import { TargetHookCode, TargetHookCommand, TargetHookValue, TargetResolveNumbers } from "./Target"
import { GXCode, GXCommandNumbers, GXFails, GXNamespace, GXNamespaceArg } from "./GXLanguage"
import { BoxRegions } from "./Regions"
import { DimOffset, DimPad, DimSize } from "../ggg/Dim"
import { Matrix } from "../ggggx"
import { isArray, isString, utf8Length } from "../common/util"
import { MemoryPool } from "../ggg/Memory"
import { ceil, min } from "../common/math"

export type MatrixReadCodeOptions = {
  header?: boolean,   // emit the replayable G30 header (index, name, size, storage)
  rank?: number,      // axes the header has to state, for a copy that has that many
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
// `fits` may end a piece sooner.
export function *ReplayPieces( dim: number[], start: number, end: number,
  fits = ( start: number, end: number ) => end ): Generator<[ number, number ]> {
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
    const pieceEnd = fits( pos, min( end, ( Math.floor( pos / span ) + 1 ) * span ) )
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

// Reserve and pay for the runs of a P/S box: up to one per row. Reports and
// returns false when it doesn't fit.
export function boxFits( machine:any, buffer:Matrix, offset:number[] = [], size:number[] = [] ) : boolean {
  if ( !offset.length && !size.length ) return true          // one run
  const rows = Math.ceil( buffer.size / ( buffer.dim[0] || 1 ) )
  if ( !machine.memory.fits( MemoryPool.Work, rows * 80 ) ) {
    machine.abortRun( GGGFail.LimitExceeded, "out of memory" )
    return false
  }
  return machine.work( rows )
}

// The work in a replayable line: a unit for each value, and one for every 8
// bytes of a text.
export const lineValues = ( line:Token ) => {
  const data = line.args?.[ line.args.length - 1 ]?.data
  if ( !isArray( data ) ) return 1
  return ( data as any[] ).reduce( ( sum, value ) => sum + 1 + ( isString( value ) ? utf8Length( value ) >> 3 : 0 ), 0 )
}

// Bytes of text a replayable line may carry, so that it stays well inside
// limits.maxLineLength. A longer text has a line to itself.
const LineText = 4096

// Where a line of texts that starts at `start` has to end.
export const textLineEnd = ( readText:( index:number ) => string|undefined ) => ( start:number, end:number ) => {
  let bytes = 0
  for ( let i = start; i < end; i++ ) {
    bytes += utf8Length( readText( i ) || "" )
    if ( bytes > LineText && i > start ) return i
  }
  return end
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
      rank = 0,
      data = true,
      encoding = "",
      region = null,
      regions = null,
      chunk = 128,
    }= options
    
    const { name = "", index = -1, dim, storage } = matrix
    // Text is always quoted, whatever encoding was asked for.
    encoding = storage.text ? storage.encoding : encoding || storage.encoding

    if ( header ) {
      if ( MatrixInit ) {
        // An unnamed buffer gets no L: L"" would assign an empty name.
        yield { command: commandName( MatrixInit ), args: [
          { code: GGG.Register, data: index },
          ...( name ? [ { code: GGG.Alias, data: name } ] : [] ),
          { code: GGG.Size, data: DimPad( dim, rank ) },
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
        for ( const [ pieceStart, pieceEnd ] of ReplayPieces( dim, chunkStart, chunkEnd, storage.text ? textLineEnd( i => matrix.readText( i ) ) : undefined ) ) {
          const data = storage.text ? matrix.data.slice( pieceStart, pieceEnd ) as string[]
            : matrix.read( pieceStart, new Array( pieceEnd - pieceStart ) ) as number[]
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
    const encoding = state.encoding?.encoding || ( buffer.storage && buffer.storage.encoding )

    // P and S give a box, component-first: P its corner (missing axes 0), S its
    // size per axis (missing axes run to the end). The box goes out as flat runs,
    // each replayed by MatrixReadCode with a coordinate P.
    if ( !boxFits( machine, buffer, state.offset, state.dim ) ) return
    const regions = BoxRegions( buffer.dim, state.offset, state.dim )

    if ( regions.length ) {
      for ( const line of MatrixReadCode( buffer, { header: false, encoding, regions } ) ) {
        // Stop between lines, never inside one a client may replay.
        if ( !machine.work( lineValues( line ) ) ) return
        machine.output( { ...line, eol: true } )
      }
    }

    machine.outputOk()
  }

  const MatrixReadHooks = {
    [Hooks.Command]: MatrixReadHookCommand,
    [Hooks.Code]: TargetHookCode,
    [Hooks.Value]: MatrixReadHookValue,
    [Hooks.End]: MatrixReadHookEnd,
  }

  return { MatrixReadCode, MatrixReadHooks }
}

const { MatrixReadCode, MatrixReadHooks } = MatrixReadForNamespace()
export { MatrixReadCode, MatrixReadHooks }