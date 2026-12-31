import { isString, isObject, isArray, isDefined, isBoolean, isNumber } from "../common/util"
import { floor, stepFloor } from "../common/math"
import { GGG, Primitive, CasedString, Token, RangeAxis, RangeAxes, Reference, UnitaryNames, HexEncodings } from "./Language"
import { HexModifiers } from "./hexlist"



type EncodingArg = string
const EncodingDefault = ""

function formatHexListItem( num, digits:number = 2, div:number = 1 ) {
  if ( !isNumber( num ) ) {
    throw new Error(`Cannot format non-number as hex list: ${num}`)
  }
  num = stepFloor( num, div )
  const max = Math.pow( 16, digits ) - 1
  num = !( num > 0 ) ? 0 : num > max ? max : num   // NaN and negatives give 0
  return num.toString(16).padStart( digits, "0" )
}

function formatHexNumber( num:number ) {
  return `0${HexEncodings.HexNumber}${num.toString(16)}`
}

// How a number that no digits can write is written, or undefined.
function formatNotFinite( num:number ) : string|undefined {
  if ( Number.isNaN( num ) ) return UnitaryNames.NotANumber
  if ( num === Infinity ) return UnitaryNames.Infinity
  if ( num === -Infinity ) return "-" + UnitaryNames.Infinity
}

export function FormatNumber( data:number, encoding?:EncodingArg ) : string {
  const symbol = formatNotFinite( data )
  if ( symbol ) return symbol
  switch ( encoding ) {
    case HexEncodings.HexNumber:
      return formatHexNumber( data )

    default:
      return data.toString()
  }
}

// A number with exactly `decimals` digits after the point. Halves round away
// from zero, on the exact value held, and nothing rounds to -0. Mirrored by
// NumberOps::format in cxx/include/ggg/NumberOps.h.
export function FormatDecimals( data:number, decimals:number ) : string {
  const symbol = formatNotFinite( data )
  return symbol ?? data.toFixed( decimals ).replace( /^-(0\.?0*)$/, "$1" )
}

export function FormatNumberFirst( data:number, encoding?:EncodingArg ) : string {
  switch ( encoding ) {
    case HexEncodings.HexList1:
    case HexEncodings.HexList2:
    case HexEncodings.HexNorm1:
    case HexEncodings.HexNorm2: {
      const { digits, div } = HexModifiers[ encoding ]
      return `0${encoding}` + formatHexListItem( data, digits, div )
    }

    default:
      return FormatNumber( data, encoding )
  }
}

export function FormatNumberSubsequent( data:number, encoding?:EncodingArg ) : string {
  switch ( encoding ) {
    case HexEncodings.HexList1:
    case HexEncodings.HexList2:
    case HexEncodings.HexNorm1:
    case HexEncodings.HexNorm2: {
      const { digits, div } = HexModifiers[ encoding ]
      return formatHexListItem( data, digits, div )
    }

    default:
      return GGG.Comma + FormatNumber( data, encoding )
  }
}

export function FormatRangeAxes( data:RangeAxes, encoding?:EncodingArg ) : string {
  return data.axes.map( a => FormatRangeAxis( a, encoding ) ).join(GGG.NextAxis)
}

export function FormatReference( data:Reference ) : string {
  const { register, subscript, offset } = data
  const hasSubscript = isArray( subscript ) ? subscript.length > 0 : !!subscript
  const at = offset ? GGG.At : ""

  return hasSubscript
    ? `${GGG.Reference}${register}${at}[${FormatData(subscript)}]`
    : `${GGG.Reference}${register}`
}

// A slot of an axis nobody wrote: ParseData leaves NaN there.
const isBlank = ( value:any ) => value === undefined || value === null || Number.isNaN( value )

// An axis component: a number, a reference written in its place (V0:$n), or
// nothing.
function FormatAxisSlot( value:any, encoding?:EncodingArg ) : string {
  if ( isBlank( value ) ) return ""
  return isObject( value ) && "register" in value
    ? FormatReference( value as Reference )
    : FormatNumber( value, encoding )
}

// As it would be written: slots left blank stay blank, so that it parses back
// to the same axis.
export function FormatRangeAxis( data:RangeAxis, encoding?:EncodingArg ) : string {
  const { start, end, step, count, multiplier, inclusive, open } = data
  if ( data.notANumber ) return UnitaryNames.NotANumber
  const slot = ( value:any ) => FormatAxisSlot( value, encoding )

  let result = slot( start )
  if ( open || !isBlank( end ) ) result += ( inclusive ? GGG.Range : GGG.Uninclusive ) + slot( end )
  if ( !isBlank( step ) ) result += GGG.Range + slot( step )
  if ( !isBlank( count ) ) result += GGG.Count + slot( count )
  if ( !isBlank( multiplier ) ) result += GGG.Multiplier + slot( multiplier )
  return result
}

export function FormatPrimitive( data:Primitive, encoding:EncodingArg = EncodingDefault ) : string {
  if ( isString( data ) ) {
    return JSON.stringify( data )
  }

  if ( isBoolean( data ) ) {
    data = data ? "1" : "0"
  }

  if ( isNumber( data ) ) {
    return FormatNumber( data )
  }

  if ( isObject( data ) ) {
    if ( "value" in data ) {
      return FormatPrimitive( data.value )
    } else if ( "axes" in data ) {
      return FormatRangeAxes( data )
    } else if ( "register" in data ) {
      return FormatReference( data )
    } else {
      return FormatRangeAxis( data )
    }
  }

  return ""
  throw new Error(`Invalid data: ${data}`)
}


export function FormatData( data:undefined|string|number|boolean|Primitive|Primitive[], encoding:EncodingArg = EncodingDefault ) : string {
  if ( !isDefined( data ) ) {
    return ""
  }

  if ( isString( data ) ) {
    return FormatPrimitive( data )
  }

  if ( isBoolean( data ) ) {
    data = data ? 1 : 0
  }

  if ( !isArray( data ) ) {
    data = [ data ]
  }

  if ( !data || !data.length ) {
    return ""
  }

  encoding = CasedString( encoding )

  if ( isArray( data ) ) {
    switch ( encoding ) {
      case HexEncodings.HexList1:
      case HexEncodings.HexList2:
      case HexEncodings.HexNorm1:
      case HexEncodings.HexNorm2: {
        const { digits, div } = HexModifiers[ encoding ]
        return `0${encoding}`+data.map( d => isNumber( d ) ? formatHexListItem( d, digits, div ) : "" ).join("")
      }

      case UnitaryNames.MinusOne:
      case UnitaryNames.Zero:
      case UnitaryNames.One:
        return data.map( d => !isNumber( d ) ? "" : d > 0 ? UnitaryNames.One : d < 0 ? UnitaryNames.MinusOne : UnitaryNames.Zero ).join("")


      case "":
      case GGG.Value:
        return data.map( d => FormatPrimitive(d, encoding ) ).join(GGG.Comma)
    }

    throw new Error(`Invalid encoding: ${encoding}`)
  }
}

// type FormatToken = string | {
//   command?: string,
//   code?: string,
//   encoding?: string,
//   args?: FormatToken[],
//   data?: any,
//   comment?: string,
// } | FormatToken[]

export type FormatProps = string | Token | string[] | Token[]

export default function Format( token : FormatProps = "" ) {
  if ( isString( token ) ) {
    return token
  }

  if ( isArray( token ) ) {
    return token.map( t => Format( t ) ).join("\n")+"\n"
  }

  if ( isObject( token ) ) {
    const {
      code,
      command,
      encoding,
      args,
      data,
      comment,
      eol,
    } = token


    let result = command || ""
    if ( code ) {
      if ( result ) result += " "
      result += code
    }

    if ( isDefined( data ) ) {
      result += FormatData( data, encoding )
    }

    if ( args ) {
      if ( result ) result += " "
      result += args.map( t => Format( t ) ).join(" ")
    }

    if ( comment ) {
      if ( !comment.startsWith(";") ) result += "; "
      result += comment
    }

    // A complete-line token terminates with a newline. String fragments and
    // nested arg sub-tokens (which never set eol) are unaffected.
    if ( eol && result.length && !result.endsWith( GGG.End ) ) {
      result += GGG.End
    }

    return result
  }

  return ""
}

export function FormatOkayNumber( num:number ) {
  // An id is an int, as in C++: NaN is 0 and the rest stop at its ends.
  num = Math.max( -2147483648, Math.min( 2147483647, num || 0 ) )
  switch ( num ) {
    case 0: return UnitaryNames.Zero
    case 1: return UnitaryNames.One
    case -1: return UnitaryNames.MinusOne
    default: return floor(num).toString()
  }
}