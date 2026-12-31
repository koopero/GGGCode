//
// Seeded program generator. Three quarters of programs are built from the
// grammar, so they get past the parser and into the commands; the rest are
// conformance programs with characters and pieces changed.
//
import { loadCases } from "../ts/cxx/cases"

export class Random {
  constructor( private state:number ) {}
  next() {                                  // mulberry32
    this.state = ( this.state + 0x6d2b79f5 ) | 0
    let t = Math.imul( this.state ^ ( this.state >>> 15 ), 1 | this.state )
    t = ( t + Math.imul( t ^ ( t >>> 7 ), 61 | t ) ) ^ t
    return ( ( t ^ ( t >>> 14 ) ) >>> 0 ) / 4294967296
  }
  chance( p:number ) { return this.next() < p }
  int( lo:number, hi:number ) { return lo + Math.floor( this.next() * ( hi - lo + 1 ) ) }
  pick<T>( list:readonly T[] ):T { return list[ this.int( 0, list.length - 1 ) ] }
  times<T>( lo:number, hi:number, make:() => T ):T[] { return Array.from( { length: this.int( lo, hi ) }, make ) }
}

// The conformance fixtures, made with G30 so a finding is a whole program that
// the CLI can run as it stands.
export const PROLOGUE = [
  "G30 L\"r\" V10,20,30",
  "G30 L\"m\" S2,3 V10:15",
  "G30 L\"bs\" S3,3 V1:9",
  "G30 L\"bd\" S3,3",
  "G30 L\"i\" V2,0,1",
  "G30 L\"k\" S3,3 GK V1",
  "G30 L\"cs\" S2,3 V1:6",
  "G30 L\"u8\" S4 T\"UNorm8\" V0,0.25,0.5,1",
  "G30 L\"tx\" S2,2 T\"Text\" V\"a\",\"new\",\"p\"",
  "S30 L\"s\" S8",
  "S30 L\"t\" S16 T\"UNorm8\"",
  "S30 L\"q\" S4 T\"Text\"",
  "S20 R\"s\" V1,2,3",
  "S20 R\"q\" V\"a\",\"new\"",
]
// Close any open block, then print every buffer and stream, so a wrong write
// shows up.
export const EPILOGUE = [ "T0", "T0", "T0", "G1", "S1", ...[ 0, 1, 2, 3, 4 ].flatMap( i => [ `S10 R${i}`, `S8 R${i} W"r"`, "G10 R\"r\"" ] ), ...[ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 ].map( i => `G10 R${i}` ) ]

const NAMES = [ "r", "m", "bs", "bd", "i", "k", "cs", "u8", "new", "it", "p", "tx" ]
const NUMBER_NAMES = NAMES.filter( name => name !== "tx" )
const STREAMS = [ "s", "t", "u", "m" ]
const ODD_NAMES = [ "", "0", "3", "99", "constructor", "__proto__", "toString", "a b", "é", "a\\\"b", "x;y", "99999999999", "1x", "-1" ]
const NORMAL = [ "0", "1", "2", "3", "4", "5", "-1", "-2", "0.5", "1.5", ".5", "-0.25", "10", "255", "1e1", "2.5e-1", "K", "Z", "N", "-K", "0X1F", "0I5A", "0G0A", "0JF", "0H80", "-0X2", "-0I12", "π", "-τ", "φ", "☃", "+3", "∞", "-∞", "∅" ]
const HOSTILE = [ "1e9", "-1e9", "1e30", "1e308", "1e999", "2147483647", "2147483648", "-2147483649", "4294967296", "99999999999", "0XFFFFFFFF", "0XFFFFFFF", "0X", "0G", "0G0", "0G0A0", "00", "007", "1.", "1.2.3", "1e", "5e-", "1e-30", "--1", "+-1", "-", ".", "0.1e1.5", "💩", "-é", "NaN", "0b1", "1_0", "1#2", "2.:4", "(3)", "1e:2", "1e+,3", "5\"a\"", "-:2", "1:#3", "]", "$r[1", "$r[0 2]", "$r@@[1]", "0G0A:5", "1..2" ]
const EDGES = [ "\"loop\"", "\"hold\"", "\"mirror\"", "\"zero\"", "0", "1", "2", "3", "9", "\"bogus\"" ]
const FILTERS = [ "\"linear\"", "\"nearest\"", "\"mean\"", "\"min\"", "\"max\"", "\"add\"", "0", "1", "2", "3", "4", "5", "-1" ]
const OPERATORS = [ "set", "add", "sub", "mult", "div", "mod", "min", "max", "neg", "abs", "sqrt", "floor", "ceil", "round", "fract", "eq", "ne", "lt", "gt", "le", "ge", "and", "or", "not", "pow", "log", "exp", "sin", "cos", "bogus" ]
const TEXT_STORAGES = [ "\"Text\"", "\"Text(3)\"", "\"Text(40)\"", "\"Text(0)\"", "1" ]
const STORAGES = [ "\"Array\"", "\"UNorm8\"", "\"Uint8\"", "\"Norm8\"", "\"Int8\"", "\"UNorm4\"", "\"Norm4\"", "\"Norm16\"", "\"Text\"", "\"Text(3)\"", "1", "0", "8", "9", "16", "255", "77", "\"nope\"" ]
// What text buffers hold: some name a buffer or procedure, some look like numbers.
const TEXTS = [ "", "a", "r", "p", "new", "bc", "5", "0H80", "é☃💡", "a longer text than fits in a small string", "say \\\"hi\\\"\\n; x", "x".repeat( 1500 ) ]
// What A41 splits at and A42 pads with; numbers that both engines write alike.
const SEPARATORS = [ "", " ", ",", "-", "a", "ab", "xx", "é", "💡", "\\n" ]
const WRITTEN = [ "0", "1", "-2", "7", "12", "255", "0.5", "-0.25", "1.5", "K", "N", "∞", "-∞", "∅" ]
const NUMBER_TEXTS = [ "5", " 12 ", "-0.5", "+3", ".5", "5.", "1e2", "2E-1", "1e", "1e999", "∞", "-∞", "∅", "K", "0x10", "1,2", "--1", "5\\n", "" ]
const ENCODINGS = [ "\"V\"", "\"0H\"", "\"0J\"", "\"0G\"", "\"0I\"", "0", "1", "2" ]

// `text` false leaves out text buffers, for what only holds for numbers.
export type GenerateOptions = { hostile:number, text?:boolean }

export class Generator {
  private static corpus?:string[]
  constructor( readonly rnd:Random, readonly options:GenerateOptions = { hostile: 0.03 } ) {}

  program():string[] {
    const { rnd } = this
    if ( rnd.chance( 0.25 ) ) return this.mutated()
    return rnd.times( 1, 7, () => this.statement( 0 ) ).flat()
  }

  number():string {
    const { rnd } = this
    if ( rnd.chance( this.options.hostile ) ) return rnd.pick( HOSTILE )
    return rnd.pick( NORMAL )
  }

  small() { return String( this.rnd.int( 0, 4 ) ) }

  name() { return this.rnd.chance( this.options.hostile * 2 ) ? this.rnd.pick( ODD_NAMES ) : this.rnd.pick( this.options.text === false ? NUMBER_NAMES : NAMES ) }

  // One slot of an axis: a number, or a reference standing in for one.
  slot( depth:number, small = false ):string {
    const { rnd } = this
    if ( depth < 3 && rnd.chance( 0.15 ) ) return this.reference( depth + 1 )
    return small && !rnd.chance( this.options.hostile ) ? this.small() : this.number()
  }

  axis( depth:number, small = false ):string {
    const { rnd } = this
    const slot = () => rnd.chance( 0.06 ) ? "" : this.slot( depth, small )
    switch ( rnd.int( 0, 9 ) ) {
      case 0: return `${slot()}:${slot()}`
      case 1: return `${slot()}>${slot()}`
      case 2: return `${slot()}:${slot()}:${slot()}`
      case 3: return `${slot()}:${slot()}/${rnd.int( 0, 6 )}`
      case 4: return `${slot()}*${slot()}`
      case 5: return rnd.pick( [ `${slot()}:`, `${slot()}>`, ":", ">", `:${slot()}`, `${slot()}<${slot()}`, `${slot()}/${slot()}`, `${slot()}:${slot()}*${slot()}`, `${slot()}:${slot()}:${slot()}:${slot()}` ] )
      default: return this.slot( depth, small )
    }
  }

  value( depth = 0, small = false ):string {
    const { rnd } = this
    if ( rnd.chance( 0.12 ) ) return rnd.times( 2, 3, () => this.axis( depth, small ) ).join( "|" )
    return this.axis( depth, small )
  }

  list( depth = 0, small = false, most = 4 ):string {
    const { rnd } = this
    const separator = () => rnd.chance( 0.03 ) ? rnd.pick( [ ",,", "\t", ",\t", "", " ,", ", " ] ) : ","
    return rnd.times( 1, most, () => this.value( depth, small ) ).reduce( ( a, b ) => a + separator() + b )
  }

  reference( depth = 0 ):string {
    const { rnd } = this
    const name = rnd.chance( 0.1 ) ? this.small() : this.name().replace( /[^\w]/g, "" )
    if ( rnd.chance( 0.3 ) ) return `$${name}`
    const end = rnd.chance( 0.02 ) ? "" : "]"
    return `$${name}${rnd.chance( 0.2 ) ? "@" : ""}[${this.list( depth + 1, true, 2 )}${end}`
  }

  string( text = this.name() ):string {
    const { rnd } = this
    if ( rnd.chance( this.options.hostile ) ) return rnd.pick( [ "\"abc", "\"a\\\"b\"", "\"\\\\\"", "\"\\n\"", "\"a;b\"", "\"a\tb\"", "\"\"", "`rest ; of line", "\"☃\"", "\"\\u0041\"", "\"a\"\"b\"", "\"a\"5" ] )
    return `"${text}"`
  }

  register():string {
    const { rnd } = this
    return rnd.chance( 0.3 ) ? String( rnd.int( 0, 9 ) ) : rnd.chance( 0.03 ) ? this.number() : this.string()
  }

  coordinates() { return this.list( 1, true, 3 ) }
  operator() { return this.rnd.chance( 0.2 ) ? String( this.rnd.int( -1, 50 ) ) : `"${this.rnd.pick( OPERATORS )}"` }
  options_( list:readonly string[] ) { return this.rnd.times( 1, 3, () => this.rnd.pick( list ) ).join( "," ) }

  // The harnesses offer "in", with text to push before each poll, and "out",
  // which they read at the end.
  stream():string[] {
    const { rnd } = this
    const reg = () => rnd.chance( 0.3 ) ? this.small() : rnd.chance( 0.03 ) ? this.number() : this.string( rnd.pick( rnd.chance( this.options.hostile * 2 ) ? ODD_NAMES : STREAMS ) )
    const buffer = () => this.register()
    const count = () => rnd.chance( 0.15 ) ? this.number() : this.small()
    const encoding = () => rnd.pick( [ ...ENCODINGS, "4", "8", "23", "24", "\"H\"" ] )
    switch ( rnd.int( 0, 9 ) ) {
      case 0: case 1: return [ this.command( "S30", [ [ "R", 0.3, reg ], [ "L", 0.7, () => this.string( rnd.pick( STREAMS ) ) ], [ "S", 0.6, () => rnd.chance( 0.2 ) ? this.number() : rnd.pick( [ "0", "1", "3", "16", "256", "257" ] ) ], [ "T", 0.3, () => rnd.pick( STORAGES ) ], [ "E", 0.3, encoding ], [ "J", 0.2, () => this.number() ], [ "M", 0.4, () => rnd.pick( [ "\"in\"", "\"in\"", "\"out\"", "\"out\"", "\"nope\"" ] ) ] ] ) ]
      case 2: case 3: case 4: return [ this.command( "S20", [ [ "R", 0.97, reg ], [ "V", 0.95, () => rnd.chance( 0.1 ) ? this.string() : this.list() ], [ "G", 0.1, () => rnd.pick( [ "K", "1", "0" ] ) ] ] ) ]
      case 5: return [ this.command( "S10", [ [ "R", 0.97, reg ], [ "P", 0.3, count ], [ "S", 0.3, count ], [ "E", 0.4, encoding ] ] ) ]
      case 6: return [ this.command( "S15", [ [ "R", 0.97, reg ], [ "S", 0.8, count ] ] ) ]
      case 7: return [ this.command( "S25", [ [ "R", 0.97, reg ], [ "W", 0.97, buffer ], [ "H", 0.5, buffer ], [ "P", 0.3, count ] ] ) ]
      case 8: return [ this.command( "S8", [ [ "R", 0.97, reg ], [ "W", 0.97, buffer ] ] ) ]
      default: return [ "S1" ]
    }
  }

  // Text buffers and streams: "tx" and "q" are there from the start.
  text():string[] {
    const { rnd } = this
    const texts = () => rnd.times( 1, 5, () => rnd.chance( 0.15 ) ? this.reference() : rnd.chance( 0.06 ) ? this.number() : this.string( rnd.pick( TEXTS ) ) ).join()
    const reg = () => rnd.chance( 0.75 ) ? "\"tx\"" : this.register()
    const box:[ string, number, () => string ][] = [ [ "P", 0.3, () => this.coordinates() ], [ "S", 0.3, () => this.coordinates() ] ]
    const cells = () => `$tx${rnd.chance( 0.1 ) ? "@" : ""}[${this.list( 1, true, 2 )}]`
    const stream = () => rnd.chance( 0.9 ) ? "\"q\"" : this.string( rnd.pick( STREAMS ) )
    if ( rnd.chance( 0.5 ) ) return this.textCommand( reg, cells )
    if ( rnd.chance( 0.35 ) ) switch ( rnd.int( 0, 6 ) ) {
      case 0: case 1: return [ this.command( "S20", [ [ "R", 0.97, stream ], [ "V", 0.95, texts ], [ "G", 0.08, () => rnd.pick( [ "K", "0" ] ) ] ] ) ]
      case 2: return [ this.command( "S30", [ [ "L", 1, stream ], [ "S", 0.4, () => rnd.pick( [ "0", "1", "3", "16" ] ) ], [ "T", 0.7, () => rnd.pick( TEXT_STORAGES ) ], [ "M", 0.6, () => rnd.pick( [ "\"in\"", "\"out\"" ] ) ] ] ) ]
      case 3: return [ this.command( "S25", [ [ "R", 1, stream ], [ "W", 1, reg ], [ "H", 0.5, () => this.register() ], [ "P", 0.3, () => this.small() ] ] ) ]
      case 4: return [ this.command( "S10", [ [ "R", 1, stream ], [ "P", 0.3, () => this.small() ], [ "S", 0.3, () => this.small() ], [ "E", 0.2, () => rnd.pick( ENCODINGS ) ] ] ) ]
      case 5: return [ this.command( "S15", [ [ "R", 1, stream ], [ "S", 0.9, () => this.small() ] ] ) ]
      default: return [ "T9 A1", `T21 R"x" ${rnd.pick( [ "A", "Y", "N" ] )}${cells()}${rnd.chance( 0.3 ) ? `,${this.string( rnd.pick( TEXTS ) )}` : ""}`, "P10 V1", "T20 L\"x\"", "P10 V2", "T0" ]
    }
    switch ( rnd.int( 0, 7 ) ) {
      case 0: case 1: case 2: return [ this.command( "G20", [ [ "R", 0.97, reg ], [ "P", 0.3, () => this.coordinates() ], [ "Q", 0.1, () => this.operator() ], [ "G", 0.2, () => rnd.pick( [ "K", "1", "0" ] ) ], [ "V", 0.95, texts ] ] ) ]
      case 3: case 4: return [ this.command( "G30", [ [ "R", 0.5, reg ], [ "L", 0.4, () => this.string() ], [ "S", 0.5, () => this.coordinates() ], [ "T", 0.7, () => rnd.pick( TEXT_STORAGES ) ], [ "G", 0.2, () => "K" ], [ "V", 0.6, texts ] ] ) ]
      case 5: return [ this.command( rnd.pick( [ "G10", "G25" ] ), [ [ "R", 1, reg ], [ "E", 0.1, () => rnd.pick( ENCODINGS ) ], ...box ] ) ]
      case 6: return [ `${rnd.pick( [ "P10 V", "P13 A", "S20 R\"s\" V", "T9 A", "T9 Y", "T9 N" ] )}${cells()}${rnd.chance( 0.3 ) ? `,${this.value()}` : ""}`, "T0" ]
      default: return [ rnd.pick( [ `T11 R${cells()}`, `G10 R${cells()}`, `G30 L${cells()} S2`, `G20 R${cells()} V7`, "G40 R\"r\" W\"tx\"", "G41 R\"r\" W\"m\" M\"tx\"", "G42 R\"tx\" W\"m\" M\"i\"", "S25 R\"s\" W\"tx\"", "S8 R\"s\" W\"tx\"" ] ) ]
    }
  }

  // A40 to A48. A number that becomes text without D has to be one that both
  // engines write alike.
  textCommand( text:() => string, cells:() => string ):string[] {
    const { rnd } = this
    const many = ( list:readonly string[], p = 0.2 ) => rnd.times( 1, 5, () => rnd.chance( p ) ? cells() : rnd.chance( p ) ? rnd.pick( WRITTEN ) : this.string( rnd.pick( list ) ) ).join()
    const numbers = () => rnd.chance( 0.03 ) ? text() : rnd.chance( 0.2 ) ? this.register() : this.string( rnd.pick( [ "r", "m", "bs", "i", "u8", "new" ] ) )
    const V:[ string, number, () => string ] = [ "V", 0.95, () => many( TEXTS ) ]
    const count = () => rnd.chance( 0.1 ) ? this.number() : String( rnd.int( 0, 9 ) )
    const D:[ string, number, () => string ] = [ "D", 0.3, () => rnd.chance( 0.1 ) ? this.number() : this.small() ]
    const B = ( p:number ):[ string, number, () => string ] => [ "B", p, () => rnd.chance( 0.1 ) ? rnd.pick( WRITTEN ) : `"${rnd.pick( SEPARATORS )}"` ]
    const into = ( buffer:() => string ):[ string, number, () => string ][] => [ [ "W", 0.98, buffer ], [ "P", 0.3, () => this.coordinates() ] ]
    switch ( rnd.int( 0, 8 ) ) {
      case 0: return [ this.command( "A40", [ ...into( text ), V, B( 0.5 ), D ] ) ]
      case 1: return [ this.command( "A40", [ ...into( text ), [ "V", 1, () => `${this.list()},${cells()}` ], B( 0.5 ), [ "D", 1, () => this.small() ] ] ) ]
      case 2: case 3: return [ this.command( "A41", [ ...into( text ), V, B( 0.6 ), [ "H", 0.4, numbers ] ] ) ]
      case 4: case 5: return [ this.command( "A42", [ ...into( text ), V, [ "S", 0.8, count ], [ "X", 0.3, count ], [ "T", 0.7, () => rnd.pick( [ "\"left\"", "\"right\"", "\"center\"", "0", "1", "2", "\"1\"", "\"up\"", "3", "-1" ] ) ], B( 0.4 ), D ] ) ]
      case 6: return [ this.command( rnd.pick( [ "A45", "A46" ] ), [ ...into( numbers ), V, [ "B", 0.95, () => many( TEXTS, 0.3 ) ], [ "N", 0.3, () => this.number() ] ] ) ]
      case 7: return [ this.command( "A47", [ ...into( numbers ), [ "V", 0.97, () => many( NUMBER_TEXTS ) ], [ "N", 0.4, () => this.number() ] ] ) ]
      default: return [ this.command( "A48", [ ...into( numbers ), V ] ) ]
    }
  }

  // `parts` with some left out and, now and then, out of order or doubled.
  command( code:string, parts:[ string, number, () => string ][] ):string {
    const { rnd } = this
    let args = parts.filter( ( [ , p ] ) => rnd.chance( p ) ).map( ( [ letter, , make ] ) => letter + make() )
    if ( rnd.chance( 0.05 ) ) args.push( `O${rnd.pick( [ "7", "0", "-1", "2.5", "$i" ] )}` )
    if ( rnd.chance( 0.05 ) ) args = args.reverse()
    if ( rnd.chance( 0.02 ) ) args.push( rnd.pick( args.length ? args : [ "" ] ) )
    if ( rnd.chance( 0.03 ) ) args.push( "; comment" )
    return [ code, ...args ].join( rnd.chance( 0.01 ) ? "" : " " )
  }

  statement( depth:number ):string[] {
    const { rnd } = this
    if ( rnd.chance( 0.15 ) ) return this.stream()
    if ( this.options.text !== false && rnd.chance( 0.15 ) ) return this.text()
    const list = () => this.list()
    const reg = () => this.register()
    const box:[ string, number, () => string ][] = [ [ "P", 0.25, () => this.coordinates() ], [ "S", 0.25, () => this.coordinates() ] ]
    switch ( rnd.int( 0, depth > 2 ? 11 : 17 ) ) {
      case 0: case 1: case 2: return [ this.command( "P10", [ [ "E", 0.12, () => rnd.pick( [ ...ENCODINGS, "4", "8", "23", "24", "-1,2", "\"8\"" ] ) ], [ rnd.pick( [ "V", "V", "X", "A" ] ), 1, list ], [ "V", 0.2, () => rnd.chance( 0.2 ) ? this.string() : list() ] ] ) ]
      case 3: return [ this.command( "P13", [ [ "A", 1, () => rnd.chance( 0.6 ) ? this.string() : list() ] ] ) ]
      case 4: case 5: return [ this.command( "G20", [ [ "R", 0.97, reg ], [ "P", 0.3, () => this.coordinates() ], [ "Q", 0.35, () => this.operator() ], [ "G", 0.2, () => rnd.pick( [ "K", "1", "0", "" ] ) ], [ "V", 0.95, list ] ] ) ]
      case 6: return [ this.command( "G10", [ [ "R", 0.97, reg ], [ "E", 0.15, () => rnd.pick( ENCODINGS ) ], ...box ] ) ]
      case 7: return [ this.command( "G30", [ [ "R", 0.4, reg ], [ "L", 0.6, () => this.string() ], [ "S", 0.6, () => this.coordinates() ], [ "T", 0.3, () => rnd.pick( STORAGES ) ], [ "G", 0.2, () => "K" ], [ "V", 0.4, list ] ] ) ]
      case 8: return [ rnd.chance( 0.2 ) ? "G1" : this.command( "G25", [ [ "R", 0.97, reg ], [ "E", 0.1, () => rnd.pick( ENCODINGS ) ], ...box ] ) ]
      case 9: return [ this.command( "G40", [ [ "R", 0.97, reg ], [ "W", 0.97, reg ], [ "T", 0.7, () => rnd.pick( [ "\"box\"", "\"map\"", "\"affine\"", "\"offset\"", "0", "1", "2", "3" ] ) ], [ "M", 0.6, () => this.list( 1, true, 9 ) ], [ "D", 0.25, () => this.small() ], ...box, [ "Q", 0.2, () => this.operator() ], [ "F", 0.5, () => this.options_( FILTERS ) ], [ "E", 0.5, () => this.options_( EDGES ) ] ] ) ]
      case 10: return [ this.command( "G41", [ [ "R", 0.97, reg ], [ "W", 0.97, reg ], [ "M", 0.97, reg ], [ "T", 0.6, () => rnd.pick( [ "\"add\"", "\"normalized\"", "\"min\"", "\"max\"", "0", "1", "2", "3" ] ) ], [ "V", 0.2, () => this.coordinates() ], [ "D", 0.25, () => this.small() ], ...box, [ "Q", 0.2, () => this.operator() ], [ "E", 0.5, () => this.options_( EDGES ) ] ] ) ]
      case 11: return [ this.command( "G42", [ [ "R", 0.97, reg ], [ "W", 0.97, reg ], [ "M", 0.97, reg ], [ "T", 0.3, () => this.small() ], [ "V", 0.4, () => this.list( 1, true, 4 ) ], [ "D", 0.25, () => this.small() ], ...box, [ "Q", 0.2, () => this.operator() ], [ "F", 0.4, () => rnd.pick( FILTERS ) ], [ "E", 0.4, () => this.options_( EDGES ) ] ] ) ]
      case 12: return [ this.command( "T9", [ [ rnd.pick( [ "A", "Y", "N" ] ), 1, list ] ] ), ...this.block( depth, true ) ]
      case 13: return [ this.command( "T9", [ [ "V", 1, list ], [ "R", 0.8, () => rnd.chance( 0.3 ) ? String( rnd.int( 0, 9 ) ) : this.string( rnd.pick( [ "it", "r", "new", "tx" ] ) ) ], [ "P", 0.2, () => this.small() ] ] ), ...this.block( depth, false ) ]
      case 14: {
        const name = rnd.chance( this.options.hostile ) ? rnd.pick( ODD_NAMES ) : rnd.pick( [ "p", "q" ] )
        return [ this.command( "T10", [ [ "L", 0.9, () => this.string( name ) ], [ "R", 0.1, reg ] ] ), ...this.block( depth, false ),
          ...( rnd.chance( 0.8 ) ? [ `T11 R"${name}"` ] : [] ) ]
      }
      case 15: return [ this.command( rnd.pick( [ "T11", "T13" ] ), [ [ "R", 0.9, () => rnd.pick( [ "\"p\"", "\"q\"", "0", "1", "\"nope\"" ] ) ] ] ) ]
      case 16: return [ this.command( "T12", [ [ "R", 0.95, () => rnd.pick( [ "\"p\"", "\"q\"", "0" ] ) ], [ "S", 0.8, () => rnd.pick( [ "0", "100", "500", "-5", "0.5", "1e30" ] ) ], [ "G", 0.6, () => rnd.pick( [ "0", "1", "2", "-1", "0.5", "1.5" ] ) ] ] ) ]
      default: return [ rnd.pick( [ "T0", "T1", "T20 L\"a\"", "T21 R\"a\"", "P99 V1", "", "OK", "O7 F3", "p10 v1", " P10 V1", "P 10 V1", "P10.7 V1", "P-10 V1", "P1:5 V1", "V1", "10", "\"x\"", "P\"a\" V1", "P V1", "P$i V1" ] ) ]
    }
  }

  block( depth:number, otherwise:boolean ):string[] {
    const { rnd } = this
    const body = rnd.times( 0, 3, () => rnd.chance( 0.2 )
      ? [ rnd.pick( [ "T20 L\"a\"", "T21 R\"a\"", "T21 R\"a\" A$i[1]", "T21 R\"b\"", "P10 V$it", "T11 R\"p\"", "T20 L\"b\"", "T1" ] ) ]
      : this.statement( depth + 1 ) ).flat()
    if ( otherwise && rnd.chance( 0.3 ) ) body.splice( rnd.int( 0, body.length ), 0, "T1" )
    return rnd.chance( 0.03 ) ? body : [ ...body, "T0" ]
  }

  mutated():string[] {
    const { rnd } = this
    const corpus = Generator.corpus ??= loadCases().filter( c => !c.needs.includes( "gggdx" ) ).map( c => c.program )
    let text = rnd.pick( corpus )
    for ( let n = rnd.int( 1, 4 ); n > 0; n-- ) {
      const at = rnd.int( 0, text.length ), size = rnd.int( 1, 4 )
      switch ( rnd.int( 0, 4 ) ) {
        case 0: text = text.slice( 0, at ) + text.slice( at + size ); break
        case 1: text = text.slice( 0, at ) + rnd.pick( [ ..." \t,:;>/*|$[]@\"\\`-+.0123456789KZNeEXGHIJVRPSLTAπ☃\n\r" ] ) + text.slice( at ); break
        case 2: text = text.slice( 0, at ) + this.number() + text.slice( at ); break
        case 3: text = text.replace( /\d+/g, d => rnd.chance( 0.2 ) ? this.number() : d ); break
        case 4: text += "\n" + rnd.pick( corpus ); break
      }
    }
    return text.split( "\n" )
  }
}
