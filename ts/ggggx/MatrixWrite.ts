import type { WorkMeter } from "../ggg/Work"
import { TextFails } from "../ggg/Matrix"
import { MemoryPool } from "../ggg/Memory"
import { isArray, isNumber, isString, isUndefined, utf8Length } from "../common/util"
import { GGG, GGGFail, Hooks, HookArgs, VecArg } from "../ggg/Language"
import Matrix from "../ggg/Matrix"
import { OperatorApply, OperatorResolve, Ops } from "./Operators"
import { TargetHookCode, TargetHookCommand, TargetHookValue, TargetResolveNumbers } from "./Target"
import { DimNext, DimOffset } from "../ggg/Dim"

function MatrixWriteHookCommand( arg:HookArgs ) {
  const { state } = arg
  TargetHookCommand( arg, { create: true } )
  // Command state persists across invocations, so every transient of a write
  // must start clean -- otherwise a later write inherits a previous command's
  // operator (a stale Q), size, or partial coordinate. Q/size args, processed
  // after this hook, override the defaults.
  state.operator = Ops.set
  state.repeat = false
  state.size = undefined
  state.coord = null
  state.exhausted = false
  state.data = []
  state.writingData = false
  state.operatorInvalid = false
  state.dropped = false
  state.textFailure = undefined
}

function MatrixWriteHookCode( arg:HookArgs ) {
  TargetHookCode( arg )

  switch( arg.code ) {
    // V is the values slot.
    case GGG.Value: {
      TargetResolveNumbers( arg )
      const { state } = arg
      state.coord = null
      state.exhausted = false
      state.writingData = true
      state.data = []

      // Resolution is deliberately deferred until V so R may be either an
      // index or a name. A missing target is reported by HookEnd as F5; do not
      // dereference it while preparing the value iterator.
      if ( !state.buffer )
        break

      state.size = SizeDefault( state.size, state.buffer.dim, state.offset )
      break
    }
  }
}

function MatrixWriteHookValue( arg:HookArgs ) {
  TargetHookValue( arg )
  const { code, state, value, machine } = arg
  switch( code ) {
    case GGG.Operator:
      state.operator = OperatorResolve( value )
      state.operatorInvalid = !state.operator
      break

    case GGG.Repeat:
      state.repeat = !!value
      break

    case GGG.Value: {
      const { buffer, offset, size, operator, repeat } = state
      let { coord } = state

      if ( !buffer )
        break

      // A buffer of numbers passes over text.
      if ( isString( value ) && !buffer.isText )
        break

      // Text can only be set.
      if ( state.operatorInvalid || ( buffer.isText && OperatorResolve( operator ) !== OperatorResolve( Ops.set ) ) ) {
        state.dropped = true            // a good Q after this V doesn't bring it back
        break
      }

      if ( repeat ) {
        if ( buffer.isText && !isString( value ) ) state.textFailure = TextFails.NotText
        state.data.push( value as number )
        break
      }

      if ( state.exhausted || state.textFailure )
        break

      // Values fill the box from P to the end of every axis. Once the box is
      // full the rest are dropped: DimNext returns null there, and treating
      // that as a fresh start would wrap them round to cell 0.
      coord = DimNext( coord, size as number[], offset )
      if ( !coord ) {
        state.exhausted = true
        break
      }
      state.coord = coord
      const matrixIndex = DimOffset( buffer.dim, coord )

      if ( buffer.isText ) {
        state.textFailure = machine.writeText( buffer, matrixIndex, value )
      } else if ( matrixIndex >= 0 ) {
        const currentValue = buffer.read( matrixIndex ) as number
        const newValue = OperatorApply( operator, currentValue, value as number )
        buffer.write( newValue, matrixIndex )
      }
    }
      break
  }
}

function MatrixWriteHookEndArg( arg:HookArgs ) {
  const { code, state, value, machine } = arg
  const { repeat } = state
  switch ( code ) {
    case GGG.Value:
      if ( repeat && state.buffer && !state.operatorInvalid && state.data.length ) {
        const { data, operator, buffer, offset, dim } = state
        if ( buffer.isText ) {
          state.textFailure = state.textFailure || MatrixWriteText( machine, buffer, data, { offset, fill: true } )
        } else MatrixWrite( buffer, { data, operator, offset, size: dim, fill: true, meter: machine.meter } )
      }
      break
  }
}

function MatrixWriteHookEnd( arg:HookArgs ) {
  const { machine, state } = arg
  // The target is looked up when V arrives. With no V there is nothing to
  // write, but a target that exists is still no error.
  if ( !state.writingData ) TargetResolveNumbers( arg )
  const { buffer } = state

  if ( !buffer ) {
    machine.outputFail( GGGFail.BufferNotFound )
  } else if ( state.operatorInvalid || state.dropped ) {
    machine.outputFail( GGGFail.BadOperator )
  } else if ( state.textFailure ) {
    machine.failText( state.textFailure )
  } else {
    machine.outputOk()
  }
}

export const MatrixWriteHooks = {
  [Hooks.Command]: MatrixWriteHookCommand,
  [Hooks.Code]: MatrixWriteHookCode,
  [Hooks.Value]: MatrixWriteHookValue,
  [Hooks.EndArg]: MatrixWriteHookEndArg,
  [Hooks.End]: MatrixWriteHookEnd,
} 

export type MatrixWriteOptions = {
  offset?: VecArg,
  size?: VecArg,
  operator?: number | string,
  data?: number | number[],
  fill?: boolean
  // The machine's work limit; past it the write stops part way. Without one, a
  // million cells is the most a write covers.
  meter?: WorkMeter
}

export type MatrixWriteArg = number | number[] | MatrixWriteOptions

export type MatrixWriteResult = {
  matrix: Matrix,
  offset: number[] | null,
}

function SizeDefault( size:number[] | null, defaultSize:number[], offset:number[] ) : number[] {
  const sized = []
  // An axis P gives past the buffer's own is 1 long, as in C++.
  for ( let i = 0; i < Math.max( defaultSize.length, offset.length ); i ++ ) {
    const o = offset[i] || 0
    const s = size?.[i] || Math.max( 0, ( defaultSize[i] ?? 1 ) - o )
    sized[i] = s
  }
  return sized
}

// The cells that values fill from `offset` on, as flat indexes: to the end of
// every axis, the first one fastest. Ends at the first place outside the matrix.
export function *MatrixCells( matrix:Matrix, offset:number[] = [] ) : Generator<number> {
  const size = SizeDefault( null, matrix.dim, offset )
  for ( let coord = DimNext( null, size, offset ); coord; coord = DimNext( coord, size, offset ) ) {
    const cell = DimOffset( matrix.dim, coord )
    if ( !( cell >= 0 && cell < matrix.size ) ) return
    yield cell
  }
}

// How many cells that is, counted up to `most`.
export function MatrixRoom( matrix:Matrix, offset:number[], most:number ) : number {
  let room = 0
  if ( most > 0 ) for ( const cell of MatrixCells( matrix, offset ) ) if ( cell >= 0 && ++room >= most ) break
  return room
}

// Put texts in the cells from `offset` on, all or nothing; `fill` empties the
// cells after them. False when something can't go in, which has been reported.
export function MatrixFillText( machine:any, matrix:Matrix, texts:string[],
  { offset = [], fill = false }:{ offset?:number[], fill?:boolean } = {} ) : boolean {
  const { longest } = matrix.storage
  const cells:number[] = []
  let work = 0, more = 0
  for ( const cell of MatrixCells( matrix, offset ) ) {
    if ( !fill && cells.length >= texts.length ) break
    const bytes = utf8Length( texts[ cells.length ] ?? "" )
    if ( longest && bytes > longest ) { machine.failText( TextFails.TooLong ); return false }
    work += 1 + ( bytes >> 3 )
    more += bytes - utf8Length( matrix.readText( cell ) || "" )
    cells.push( cell )
  }
  if ( !machine.work( work ) ) return false
  if ( !machine.memory.add( matrix, MemoryPool.Matrix, more ) ) { machine.failText( TextFails.OutOfMemory ); return false }
  cells.forEach( ( cell, i ) => matrix.writeText( texts[ i ] ?? "", cell ) )
  return true
}

// Write a list to a text buffer for a program, from `offset` to the end of every
// axis; `fill` repeats it. Stops at the first value that can't go in and answers
// why; the ones before it stay.
export function MatrixWriteText( machine:any, matrix:Matrix, data:( string|number )[],
  { offset = [], fill = false }:{ offset?:number[], fill?:boolean } = {} ) : TextFails|undefined {
  const size = SizeDefault( null, matrix.dim, offset )
  let coord = DimNext( null, size, offset )
  for ( let i = 0; coord && ( fill || i < data.length ); i++ ) {
    if ( !machine.work() ) return
    const failure = machine.writeText( matrix, DimOffset( matrix.dim, coord ), data[ i % data.length ] )
    if ( failure ) return failure
    coord = DimNext( coord, size, offset )
  }
}

export function MatrixWrite( matrix?:Matrix, options:MatrixWriteArg = {} ) : MatrixWriteResult {
  if ( isNumber( options ) || isArray( options ) ) {
    options = { data: options as number | number[] }
  }

  const { operator = Ops.set, fill = false, meter } = options
  let { offset = 0, size, data } = options

  if ( isUndefined( data ) ) {
    data = []
  } else if ( isNumber( data ) ) {
    data = [ data ]
  }

  if ( isNumber( size ) ) {
    size = [ size ]
  }
  
  if ( !matrix ) {
    if ( !size ) {
      size = [ data.length ]
    }
    matrix = new Matrix( { dim: size } )
  } 

  if ( isNumber( offset ) ) {
    offset = [ offset ]
  }

  size = SizeDefault( size, matrix.dim, offset )

  let dataIndex = 0
  let coord: number[] | null = DimNext( null, size as number[], offset ) || []

  let count = 1000000
  while ( coord ) {
    if ( meter && !meter.spend() ) break
    const value = data[dataIndex]
    const matrixIndex = DimOffset( matrix.dim, coord )

    if ( matrixIndex >= 0 ) {
      const currentValue = matrix.read( matrixIndex ) as number
      const newValue = OperatorApply( operator, currentValue, value )
      matrix.write( newValue, matrixIndex )
    }

    dataIndex ++
    if ( dataIndex >= data.length ) {
      if ( fill ) {
        dataIndex = 0
      } else {
        break
      }
    }

    coord = DimNext( coord, size as number[], offset )

    if ( !meter && count -- <= 0 ) {
      console.warn( "MatrixWrite: Too many iterations, breaking loop to prevent infinite loop", { coord, size, offset } )
      break
    }
  }

  return { matrix: matrix as Matrix, offset: coord }
}
