import { isArray, isNumber, isObject, isUndefined, isString, utf8Length } from "../common/util"
import { RangeAxis, RangeAxes, Reference, ValueWithEncoding, Primitive } from "./Language"
import { floor } from "../common/math"
import ParseData from "./ParseData"
import type { WorkMeter } from "./Work"
import { Matrix } from "../ggggx"

const isUsable = ( v ) => isNumber( v ) && !isNaN( v )
const isBlank = ( v ) => isUndefined( v ) || v === null || isNaN( v )

// A blank end has no extent of its own, so what it means depends on whether a
// register is in scope. WITH a register the range runs to that register's
// dimension ($q[1:] / $q[1>] sweep to the end of q). WITHOUT one there is no
// dimension to run to, so the axis is pinned to its start and yields exactly one
// value -- which is what keeps register-less forms like V1|2|3 and V2*10 single
// points. Explicit ranges (a:b) carry their own end and are never touched.
const pinBlankEnd = ( a:RangeAxis ):RangeAxis =>
  isBlank( a.end ) ? { ...a, end: a.start, inclusive: true } : a

// Any axis component may be a reference ($m[0|$x], $r[$i:2], V0:$n). These
// are the slots it can fill, in the order references expand.
const AXIS_SLOTS = [ "start", "end", "step", "count", "multiplier" ] as const
const isReference = ( v ):v is Reference => !!v && typeof v === "object" && "register" in v

export type SolveOptions = {
  MatrixResolve?: ( name:string ) => Matrix
  solveStrings?: boolean
  // Steps the solver may take, counted down as it goes. Cells a subscript
  // passes over cost a step too: they yield nothing but still take time.
  // The machine's own allowance is spent too, when it is given.
  budget?: { steps:number, meter?:WorkMeter }
}

// Thrown when the budget is spent.
export class SolveOverflow extends Error {}

type SolveArgument = Primitive | Primitive[]

export function* Solve( arg:SolveArgument, options:SolveOptions = {
  solveStrings: true
} ):Generator<number|string> {
  const { MatrixResolve, solveStrings = true, budget } = options
  yield* solve( arg )

  function spend() {
    if ( budget && --budget.steps < 0 ) throw new SolveOverflow( "too many values" )
    if ( budget?.meter && !budget.meter.spend() ) throw new SolveOverflow( budget.meter.reason || "stopped" )
  }

  // C++ recurses over axes that hold references or name cells, so it stops at
  // this many (Machine.h, maxNesting).
  function limitAxes( axes:RangeAxis[] ) {
    if ( budget && axes.length > 64 ) throw new SolveOverflow( "too many values" )
  }

  // Resolves one axis against whatever dimension is available. An OPEN axis
  // ("1:", "1>") sweeps to openDim -- the size of the register it was written
  // against. Anything else with a blank end has no extent to sweep, so it pins
  // to a single point; that is what keeps register-less V1|2|3 and V2*10 points.
  function* solveOneAxis( axis:RangeAxis, dimension:number, hasDim:boolean, sweepBlank:boolean, stride:number ):Generator<number> {
    // An open axis sweeps only when a real dimension is in scope; register-less
    // "V1:" has nothing to sweep to and stays a point. A lone axis value pins
    // even when a dimension IS available, so $r[1|1] stays one coordinate.
    // sweepBlank is the legacy bare-register span, where a blank end sweeps too.
    if ( axis.notANumber ) {
      spend()
      yield NaN
      return
    }
    const sweep = ( axis.open && hasDim ) || sweepBlank
    const resolved = sweep ? axis : pinBlankEnd( axis )
    yield* solveRangeAxis( resolved, dimension, stride )
  }

  function* solve( value:any, register?:Matrix, openDim?:number ):Generator<number|string> {
    if ( value === true ) {
      yield 1
    } else if ( isString( value ) ) {
      if ( !solveStrings ) {
        yield value
      } else {
        const [ data ] = ParseData( value )
        if ( data ) {
          yield* solve( data )
        }
      }
    } else if ( isNumber( value ) ) {
      yield value
    } else if ( isArray( value ) ) {
      // Carry openDim into each item: a subscript arrives here as an array, and
      // an open axis inside it resolves against the register's dimension.
      for ( const item of value ) {
        yield* solve( item, register, openDim )
      }
    } else if ( isObject( value ) ) {
      if ( "value" in value ) {
        yield* solve( ( value as ValueWithEncoding ).value )
      } else if ( "axes" in value ) {
        yield* solveRangeAxes( value as RangeAxes, register, openDim )
      } else if ( "register" in value ) {
        yield* solveReference( value as Reference )
      } else {
        const hasDim = openDim !== undefined || !!register
        const dim = openDim !== undefined ? openDim
          : register ? register.getSize() : 1
        for ( const axis of expandAxisReferences( readAxis( value as RangeAxis ) ) ) {
          yield* solveOneAxis( axis, dim, hasDim, !!register, 1 )
        }
      }
    }
  }

  // Read an axis's references, each once and before the axis yields anything: the
  // command taking the values may be writing to the buffer they come from.
  function readAxis( axis:RangeAxis ):RangeAxis {
    let read = axis as any
    for ( const key of AXIS_SLOTS ) {
      if ( isReference( axis[ key ] ) ) read = { ...read, [ key ]: referenceNumbers( axis[ key ] as any ) }
    }
    return read
  }

  // The same for one item of a subscript.
  function readItem( item:any ) {
    if ( isReference( item ) ) return referenceNumbers( item )
    if ( !isObject( item ) || isArray( item ) || "value" in item ) return item
    return "axes" in item ? { axes: ( item as RangeAxes ).axes.map( readAxis ) } : readAxis( item as RangeAxis )
  }

  // An axis with references in its slots, as one plain axis per combination of
  // their values: a reference yielding several values gives one axis (so one
  // coordinate, or one range) per value, and one yielding none gives no axis.
  // The earliest slot varies slowest. An axis with no references is yielded as is.
  function* expandAxisReferences( axis:RangeAxis, slot = 0 ):Generator<RangeAxis> {
    if ( slot == AXIS_SLOTS.length ) {
      yield axis
      return
    }
    const key = AXIS_SLOTS[ slot ]
    const component = ( axis as any )[ key ]
    if ( isArray( component ) ) {
      for ( const value of component as number[] ) {
        spend()
        yield* expandAxisReferences( { ...axis, [ key ]: value, ...( isNaN( value ) ? { notANumber: true } : {} ) }, slot + 1 )
      }
    } else {
      yield* expandAxisReferences( axis, slot + 1 )
    }
  }

  // What a reference gives where only a number can go, in an axis or a
  // subscript: text yields nothing there.
  function referenceNumbers( value:Reference ):number[] {
    return [ ...solveReference( value ) ].filter( isNumber )
  }

  // A text buffer yields its cells' text, for the command to take as it would a
  // quoted string.
  function* readCell( reg:Matrix, index:number ):Generator<number|string> {
    if ( reg.isText ) {
      const text = reg.readText( Math.trunc( index ) )
      if ( text === undefined ) return
      if ( budget?.meter && !budget.meter.spendText( utf8Length( text ) ) ) throw new SolveOverflow( budget.meter.reason || "stopped" )
      yield text
      return
    }
    const val = reg.readNumber( index )
    // NaN is yielded too: dropping it would move every value after it.
    if ( isNumber( val ) ) yield val
  }

  function* solveReference( value:Reference ):Generator<number|string> {
    const { register, subscript, offset } = value
    const reg = MatrixResolve && MatrixResolve( register )
    if ( reg ) {
      // Bare $name (no subscript) reads the whole register in order.
      if ( !subscript || ( isArray( subscript ) && subscript.length === 0 ) ) {
        const size = reg.getSize()
        for ( let i = 0; i < size; i++ ) {
          spend()
          yield* readCell( reg, i )
        }
        return
      }
      const size = reg.getSize()
      // $x[...] reads the cells $x@[...] names; @ yields their flat offsets.
      const items = isArray( subscript ) ? subscript : [ subscript ]
      for ( const index of subscriptOffsets( items as any[], reg ) ) {
        if ( offset ) {
          yield index
        } else if ( index < size ) {   // a fraction of a cell can run past the end
          yield* readCell( reg, index )
        }
      }
    }
  }

  // The cells a subscript names, as flat offsets into reg. A segment with one
  // axis is a flat index (an open range runs to the end of the buffer); one
  // with several axes (a|b) is a coordinate, each axis against the buffer's
  // own dimension and stride. Anything outside the buffer names no cell.
  function* subscriptOffsets( subscript:any[], reg:Matrix ):Generator<number> {
    const size = reg.getSize()
    for ( const item of subscript.map( readItem ) ) {
      if ( item && typeof item === "object" && "axes" in item ) {
        yield* coordinateOffsets( ( item as RangeAxes ).axes, reg )
      } else {
        // A number, a one-axis range, or a nested reference's values.
        for ( const index of solve( item, undefined, size ) ) {
          if ( isNumber( index ) && isUsable( index ) && index >= 0 && index < size ) {
            yield index
          }
        }
      }
    }
  }

  // A lone axis value is that exact coordinate, an open range sweeps the
  // axis's dimension, and a coordinate outside its axis is skipped rather than
  // spilling into the next row.
  function* coordinateOffsets( axes:RangeAxis[], reg:Matrix ):Generator<number> {
    limitAxes( axes )
    const dims = reg.getDimensions()
    const strides:number[] = []
    let stride = 1
    for ( let i = 0; i < axes.length; i++ ) {
      strides.push( stride )
      stride *= dims[ i ] || 1
    }

    yield* walkAxes( axes, function* ( index ) {
      const dim = dims[ index ] || 1
      for ( const axis of expandAxisReferences( axes[ index ] ) ) {
        for ( const coord of solveOneAxis( axis, dim, true, false, 1 ) ) {
          if ( isUsable( coord ) && coord >= 0 && coord < dim ) yield coord * strides[ index ]
        }
      }
    } )
  }

  // Every sum of one value from each axis, axis 0 fastest. A loop, not a
  // recursion: a line can hold thousands of axes.
  function* walkAxes( axes:RangeAxis[], valuesOf:( index:number ) => Generator<number> ):Generator<number> {
    const open = [ { values: valuesOf( axes.length - 1 ), offset: 0 } ]
    while ( open.length ) {
      const { values, offset } = open[ open.length - 1 ]
      const next = values.next()
      if ( next.done ) {
        open.pop()
      } else if ( open.length === axes.length ) {
        yield next.value + offset
      } else {
        open.push( { values: valuesOf( axes.length - 1 - open.length ), offset: next.value + offset } )
      }
    }
  }

  function* solveRangeAxis( value:RangeAxis, dimension:number, stride:number ):Generator<number> {
    let { start, end, count, step, multiplier, inclusive } = value

    start = start || 0
    

    if ( isBlank( multiplier ) ) {
      multiplier = stride
    }

    // A blank end runs to the dimension, whether the range was written ":" or
    // ">" -- the two differ only in whether the endpoint itself is included
    // (handled by the count below). Callers with no register pin the end to the
    // start before getting here, so this only fires when a dimension is real.
    if ( isBlank( end ) ) {
      end = inclusive ? dimension - 1 : dimension
    }

    // Where a counted range stops: the end as written. (n - 1) * (1 / (n - 1))
    // is a hair under 1 for some n, enough to name the cell before.
    let last:number|undefined
    if ( !step ) {
      if ( count ) {
        if ( inclusive && count > 1 && count === floor( count ) ) last = end
        step = (end-start) / ( count - ( inclusive ? 1 : 0 ) )
      } else {
        step = 1
      }
    }

    if ( isBlank( count ) ) {
      if ( step ) {
        count = floor( (end-start) / step )
        if ( inclusive ) count++
      } else {
        count = 1
      }
    }

    // Multiplied, not summed: adding the step up drifts, and 2:4/4 must end on
    // 4 exactly to name cell 4. Step 0 is the start itself, as a count of 1
    // leaves the step infinite.
    for ( let i = 0; i < count; i++ ) {
      spend()
      const at = !i ? start : last !== undefined && i === count - 1 ? last : start + i * step
      yield at * multiplier
    }
  }

  function* solveRangeAxes( value:RangeAxes, register?:Matrix, openDim?:number ):Generator<number> {
    if ( value.axes.some( axis => AXIS_SLOTS.some( slot => isReference( axis[ slot ] ) ) ) ) limitAxes( value.axes )
    const axes = value.axes.map( readAxis )
    const dimensions:number[] = register ? register.getDimensions() : []
    const strides:number[] = []
    let stride = 1
    for ( let i = 0; i < axes.length; i++ ) {
      strides.push( stride )
      const dim = (dimensions[ i ] as number) || 1
      stride *= dim
    }

    const hasDim = openDim !== undefined || !!register
    yield* walkAxes( axes, function* ( index ) {
      const dim = openDim !== undefined ? openDim : (dimensions[ index ] as number) || 1
      for ( const axis of expandAxisReferences( axes[ index ] ) ) {
        yield* solveOneAxis( axis, dim, hasDim, !!register, strides[ index ] )
      }
    } )
  }
}
