import NamedList, { NamedListItem } from "../ggg/NamedList"
import { GGG, HexEncodings } from "../ggg/Language"
import { isDefined, isNumber, isObject, isString } from "../common/util"
import { max, min, stepFloor } from "../common/math"

export type StorageClass = number[] | Uint8Array | Int8Array | Uint16Array | Int16Array | Uint32Array | Int32Array | Float32Array | Float64Array
export enum StorageTypeNames {
  Default = "Array",
  UNorm2 = "UNorm2", Norm2 = "Norm2",
  UNorm4 = "UNorm4", Norm4 = "Norm4",
  UNorm6 = "UNorm6", Norm6 = "Norm6",
  UNorm8 = "UNorm8", Norm8 = "Norm8",
  UNorm12 = "UNorm12", Norm12 = "Norm12",
  UNorm14 = "UNorm14", Norm14 = "Norm14",
  UNorm16 = "UNorm16", Norm16 = "Norm16",
  UInt8 = "Uint8", Int8 = "Int8",
  Text = "Text",
}


export type StorageProps = string | number | NamedListItem & {
  dim?: number[],
  dataClass?: any,
  norm1?: number,
  normClamp?: boolean,
  encoding?: string,
  range?: null | [number,number],
}

export type StorageType = {
  index: number,
  name: string,
  description: string,
  dataClass: new ( length:number ) => any,
  norm1: number,
  range: null | [number,number],
  encoding: string,
  cxxStorage: string,
  // Cells are strings, not numbers.
  text?: boolean,
  // The most bytes of UTF-8 a text cell may hold; undefined is no limit.
  longest?: number,
}

export const StorageDefault : StorageType = { 
  index: 0, 
  name: StorageTypeNames.Default, 
  description: "Unbounded numeric values; wire and stored values are unchanged.",
  dataClass: Array, 
  encoding: GGG.Value, 
  norm1: 1, 
  range: null,
  cxxStorage: "float",
}

type RangeType = [number,number]
const RangeU8:RangeType = [0,255]
const RangeI8:RangeType = [-128,127]
const RangeU16:RangeType = [0,65535]
const RangeI16:RangeType = [-32768,32767]
const RangeU32:RangeType = [0,4294967295]
const RangeI32:RangeType = [-2147483648,2147483647]

// `encoding` is how G10 (and S10, and a stream bound to the host) writes values
// by default. It must carry every value the storage holds, so a read replays
// exactly: only UNorm8 fits 0H (n/255), Uint8 fits raw 0G, and the signed and
// scaled types need decimal.
export const StorageTypes = new NamedList<StorageType>( [
  StorageDefault,
  // `encoding` is what a buffer reads out in, so it has to hold every value the
  // storage does: 0H covers 0..1 in steps of 1/255, 0G whole numbers 0..255.
  { index: 8, name: StorageTypeNames.UNorm8, description: "Normalized wire values 0..1; stored as unsigned 8-bit 0..255.", dataClass: Uint8Array, encoding: HexEncodings.HexNorm2, norm1: 255, range: RangeU8, cxxStorage: "uint8_t" },
  { index: 255, name: StorageTypeNames.UInt8, description: "Integer wire values 0..255; stored as unsigned 8-bit.", dataClass: Uint8Array, encoding: HexEncodings.HexList2, norm1: 1, range: RangeU8, cxxStorage: "uint8_t" },
  { index: 9, name: StorageTypeNames.Norm8, description: "Normalized wire values approximately -1..1; stored as signed 8-bit.", dataClass: Int8Array, encoding: GGG.Value, norm1: 127, range: RangeI8, cxxStorage: "int8_t" },
  { index: 10, name: StorageTypeNames.Int8, description: "Integer wire values -128..127; stored as signed 8-bit.", dataClass: Int8Array, encoding: GGG.Value, norm1: 1, range: RangeI8, cxxStorage: "int8_t" },
  { index: 11, name: StorageTypeNames.UNorm4, description: "Unsigned fixed-point wire values scaled by 16 into 8-bit storage.", dataClass: Uint8Array, encoding: GGG.Value, norm1: 16, range: RangeU8, cxxStorage: "uint8_t" },
  { index: 12, name: StorageTypeNames.Norm4, description: "Signed fixed-point wire values scaled by 8 into 8-bit storage.", dataClass: Int8Array, encoding: GGG.Value, norm1: 8, range: RangeI8, cxxStorage: "int8_t" },
  // Signed 16-bit normalized (q15: OneValue 2^15-1). Float-text wire encoding for
  // now -- HexNorm* only cover 1 byte; 16-bit hex serialization is a follow-up.
  { index: 16, name: StorageTypeNames.Norm16, description: "Normalized wire values approximately -1..1; stored as signed 16-bit.", dataClass: Int16Array, encoding: GGG.Value, norm1: 32767, range: RangeI16, cxxStorage: "int16_t" },
  { index: 1, name: StorageTypeNames.Text, description: "Text of any length, one to a cell. Text(16) takes at most 16 bytes of UTF-8.", dataClass: Array, encoding: GGG.Value, norm1: 1, range: null, cxxStorage: "String", text: true },
] )

// A storage by index or name, as T gives it. "Text(16)" is Text with a longest
// length. It is not in the table, so only what holds text should ask here.
export function StorageGet( id:string|number ) : StorageType|undefined {
  const limited = isString( id ) && /^Text\(([1-9]\d{0,8})\)$/.exec( id )
  return limited
    ? { ...StorageTypes.get( StorageTypeNames.Text )!, name: id as string, longest: Number( limited[1] ) }
    : StorageTypes.get( id )
}


export function StorageFromDepth( depth:number ) {
  switch( depth ) {
    case 8: return StorageTypeNames.Norm8
  }

  return StorageTypeNames.Default
}

export function Storage( storage:StorageProps ) : StorageType {
  if ( storage as StorageType ) {
    return storage as StorageType
  }

  if ( isString( storage ) || isNumber( storage ) ) {
    storage = StorageTypes.get( storage )
  }

  storage = storage || StorageDefault

  return storage as StorageType
}

export function StorageValueNorm( storage:StorageProps, value:number ) {
  storage = Storage( storage )
  const { norm1 = 1, range = null } = storage
  let norm = value * norm1
  if ( range ) {
    norm = min( max( stepFloor( value, norm1 ), range[0] ), range[1] )
  }
  return norm
}

export function StorageNormValue( storage:StorageProps, norm:number ) {
  storage = Storage( storage )
  const { norm1 = 1 } = storage
  const value = norm / norm1
  return value
}

// Bytes one stored value takes: a number is 8 in a plain array. A text cell is
// its string's own fields; Matrix.textBytes counts what the strings hold.
export const StorageBytes = ( storage:StorageType ) : number => storage.text ? 24 :
  ( storage.dataClass as { BYTES_PER_ELEMENT?:number } ).BYTES_PER_ELEMENT || 8
