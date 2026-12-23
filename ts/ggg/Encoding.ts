import { floor, saturate, abs, max, min } from "../common/math"
import { GGG, UnitaryNames, HexEncodings } from "./Language"

enum EncodingIndexes {
  EncodedZero = 0,
  Data = 1,
  Dimension = 10,
  HexNumber = 16,
  HexNorm2 = 255,
  HexNorm1 = 22,
  HexList2 = 23,
  HexList1 = 24,
}

function representHex ( digits:number, normal:boolean ) {
  if ( normal ) {
    return ( value:number, allowQuantize:number ) => {
      const quant = floor( saturate( value ) * (16 ** digits - 1) ) / (16 ** digits - 1)
      return abs( value - quant ) <= allowQuantize
    }
  } else {
    const maxValue = 16 ** digits - 1
    return ( value:number, allowQuantize:number ) => {
      const quant = max( 0, min( maxValue, floor( value ) ) )
      return abs( value - quant ) <= allowQuantize
    }
  }
}

function respresentUnitary() {
  return ( value:number ) => value == 0 || value == 1 || value == -1
}

const HexOverhead = 2

const EncodingShortestOptions = [ 
  { name: UnitaryNames.Zero, overhead: 0, canRepresent: respresentUnitary() },
  { name: HexEncodings.HexList1, overhead: HexOverhead, canRepresent: representHex( 1, false ) },
  { name: HexEncodings.HexNorm1, overhead: HexOverhead, canRepresent: representHex( 1, true ) },
  { name: HexEncodings.HexList2, overhead: HexOverhead, canRepresent: representHex( 1, false ) },
  { name: HexEncodings.HexNorm2, overhead: HexOverhead, canRepresent: representHex( 1, true ) },
  { name: GGG.Data, overhead: 1, canRepresent: () => true },
]


export function EncodingShortest( values:number[], allowQuantize:number = 0 ) {
  const list = EncodingShortestOptions
  let working = list.map( ( option, index ) => index )

  for ( const value of values ) {
    working = working.filter( option => {
      const encoding = list[ option]
      return encoding.canRepresent( value, allowQuantize )
    } )
  } 
}