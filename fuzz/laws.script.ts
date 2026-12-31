//
// The second fuzzer: laws that hold within one engine, so a bug that both
// engines share shows up too. Each law makes a program two ways and compares
// what they print. See fuzz/README.md.
//
import { parseArgs } from "util"
import { buildHarness, Engine, EngineName } from "./engines"
import { difference, plainNumber, tidy } from "./oracle"
import { explainedBy, loadKnown } from "./known"
import { Generator, PROLOGUE, Random } from "./generate"
import { minimize } from "./minimize"
import { HexModifiers } from "../ts/ggg/hexlist"

const { values } = parseArgs( { options: {
  seed: { type: "string", default: String( Date.now() % 1e9 ) },
  seconds: { type: "string", default: "40" },
  lanes: { type: "string", default: "3" },
  only: { type: "string" },              // comma list of laws
} } )

type Engines = Record<EngineName, Engine>
type Law = {
  engines:EngineName[]
  // Set when the lines are statements, which can be dropped one by one. Other
  // laws give each line a part to play.
  shrink?:boolean
  make:( rnd:Random ) => string[]
  // Undefined when the law holds for these lines, or doesn't apply to them.
  check:( lines:string[], engine:Engine, all:Engines ) => Promise<string|undefined>
}

const INDEXES = [ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 ]
const READ = [ "G1", ...INDEXES.map( i => `G10 R${i}` ) ]
const MARK = "P13 A\"~~~~\""

const generator = ( rnd:Random, text = false ) => new Generator( rnd, { hostile: 0, text } )
const statements = ( rnd:Random, most:number, keep:RegExp ) => {
  const lines:string[] = []
  const g = generator( rnd, true ), count = rnd.int( 1, most )
  while ( lines.length < count ) {
    const next = g.statement( 3 )
    if ( next.every( l => keep.test( l ) ) ) lines.push( ...next )
  }
  return lines
}

// The numbers in a line of output, each hex list as its stored steps.
const hexList = /0[GHIJ][0-9a-f]+/g
const quantities = ( line:string ) => ( line.match( /0[GHIJ][0-9a-f]+|-?[\d.]+(e-?\d+)?/g ) ?? [] ).flatMap( word => {
  const list = HexModifiers[ word[1] ]
  if ( !list ) return [ { n: Number( word ), hex: false } ]
  return ( word.slice( 2 ).match( new RegExp( `.{${list.digits}}`, "g" ) ) ?? [] ).map( d => ( { n: parseInt( d, 16 ), hex: true } ) )
} )

async function run( engine:Engine, lines:string[] ):Promise<string[]> {
  const r = await engine.run( lines.join( "\n" ) )
  if ( r.state !== "ok" ) throw new Error( `${engine.name} ${r.state}: ${r.log.slice( 0, 300 )}` )
  return r.out.split( "\n" )
}
class Unfair extends Error {}
const at = ( out:string[] ) => {
  const found = out.map( l => /^; ?~~~~/.test( l ) ).lastIndexOf( true )
  // Past a limit the whole program ends, which says nothing about the law.
  if ( found < 0 && out.some( l => / F9\b/.test( l ) ) ) throw new Unfair()
  if ( found < 0 ) throw new Error( `no marker in ${out.join( " / " ).slice( 0, 200 )}` )
  return found
}
// What came out after the marker, without OK lines.
const after = ( out:string[] ) => out.slice( at( out ) + 1 )
const data = ( out:string[] ) => out.filter( l => l && !/^O\S/.test( l ) )
const failed = ( out:string[] ) => out.some( l => /^O\S+ F/.test( l ) )
const compare = ( a:string[], b:string[], what:string ) => {
  const d = difference( a.join( "\n" ), b.join( "\n" ) )
  return d && d.replace( /^line \d+: ts/, `${what}: first` ).replace( "| c++", "| second" )
}
const numbers = ( line:string ) => ( line.match( /V(\S*)/ )?.[1] ?? "" ).split( "," ).map( plainNumber )

const consumers:Record<string, ( list:string ) => string[]> = {
  buffer: list => [ `G30 L"tmp" V${list}`, MARK, "P10 V$tmp" ],
  write: list => [ "G30 L\"tmp\" S400", `G20 R"tmp" V${list}`, MARK, "P10 V$tmp" ],
  loop: list => [ MARK, `T9 V${list} R"it"`, "P10 V$it", "T0" ],
  letter: list => [ MARK, `P10 X${list}` ],
  procedure: list => [ "T10 L\"z\"", `P10 V${list}`, "T0", MARK, "T11 R\"z\"" ],
}

const LAWS:Record<string, Law> = {
  // G1 and G10 answers, run on another machine, make the same buffers.
  replay: {
    engines: [ "ts", "double" ],
    shrink: true,
    make: rnd => statements( rnd, 5, /^(G(20|30|40|41|42)|A4\d) / ),
    check: async ( lines, engine, all ) => {
      const out = data( after( await run( engine, [ ...PROLOGUE, ...lines, MARK, ...READ ] ) ) )
      for ( const other of [ all.ts, all.double ] ) {
        const again = data( after( await run( other, [ ...out, MARK, ...READ ] ) ) )
        const d = compare( out, again, `${engine.name} replayed on ${other.name}` )
        if ( d ) return d
      }
    },
  },
  // The same for encoded reads of values the encoding can hold.
  encoded: {
    engines: [ "ts", "double" ],
    make: rnd => {
      const [ code, top ] = rnd.pick( [ [ "0H", 1 ], [ "0J", 1 ], [ "0G", 255 ], [ "0I", 15 ] ] as const )
      const T = rnd.pick( top === 1 ? [ "Array", "UNorm8" ] : [ "Array", "Uint8" ] )
      return [ `G30 R3 T"${T}" S${rnd.int( 1, 5 )},${rnd.int( 1, 70 )} V${rnd.times( 1, 40, () => ( rnd.next() * top ).toFixed( rnd.int( 0, 4 ) ) ).join()} G1`, `G10 R3 E"${code}"` ]
    },
    check: async ( [ make, read ], engine, all ) => {
      const first = data( after( await run( engine, [ ...PROLOGUE, make, MARK, read ] ) ) )
      for ( const other of [ all.ts, all.double ] ) {
        const again = data( after( await run( other, [ ...PROLOGUE, make.replace( / V.*/, "" ), ...first, MARK, read ] ) ) )
        if ( first.join() !== again.join() ) return `${engine.name} replayed on ${other.name}: first ${first.join( " / " ).slice( 0, 150 )} | second ${again.join( " / " ).slice( 0, 150 )}`
      }
    },
  },
  // An S10 answer fills another stream of the same storage with the same values.
  stream: {
    engines: [ "ts", "double" ],
    make: rnd => [
      `S30 L"q" S256 T"${rnd.pick( [ "Array", "UNorm8", "Uint8", "Norm8", "Int8", "UNorm4", "Norm4", "Norm16" ] )}"`,
      `S20 R"q" V${rnd.times( 1, 40, () => ( ( rnd.next() * 2.4 - 1.2 ) * rnd.pick( [ 1, 1, 20, 200 ] ) ).toFixed( rnd.int( 0, 6 ) ) ).join()}`,
    ],
    check: async ( [ open, push ], engine, all ) => {
      const first = data( after( await run( engine, [ ...PROLOGUE, open, push, MARK, "S10 R\"q\"" ] ) ) )
      if ( first.length !== 1 ) return `${engine.name}: ${first.length} lines from S10`
      for ( const other of [ all.ts, all.double ] ) {
        const again = data( after( await run( other, [ ...PROLOGUE, open, ...first, MARK, "S10 R\"q\"" ] ) ) )
        const d = compare( first, again, `${engine.name} replayed on ${other.name}` )
        if ( d ) return d
      }
    },
  },
  // G25 answers keep a mirror in step, however the polls and writes interleave.
  watch: {
    engines: [ "ts", "double" ],
    shrink: true,
    make: rnd => Array.from( { length: rnd.int( 1, 4 ) }, () => [
      ...statements( rnd, 3, /^(G(20|30 R|40|41|42|25) ?|A4\d|T10|T0|T11)/ ), `G25 R${rnd.int( 0, 7 )}`,   // a new buffer is watched at the end, in index order
    ] ).flat().map( l => /^G25/.test( l ) ? l.replace( / E\S*/g, "" ) : l ),
    check: async ( lines, engine ) => {
      const out = await run( engine, [ ...PROLOGUE, ...INDEXES.map( i => `G25 R${i}` ), ...lines, "T0", "T0", ...INDEXES.map( i => `G25 R${i}` ), MARK, ...READ ] )
      const mark = at( out )
      const sent = out.slice( 0, mark ).filter( l => /^G[23]0 /.test( l ) )
      const mirror = await run( engine, [ ...sent, MARK, ...READ ] )
      const names = ( list:string[] ) => data( list ).map( l => l.replace( / L"(\\.|[^"\\])*"/, "" ) )
      const have = names( out.slice( mark + 1 ) ), want = names( after( mirror ) )
      return compare( have.sort(), want.sort(), `${engine.name} watched` )
    },
  },
  // A list means the same wherever it is used.
  list: {
    engines: [ "ts", "double", "float", "fixed" ],
    make: rnd => [ generator( rnd ).list() ],
    check: async ( [ list ], engine ) => {
      // An open subscript or string takes in whatever is written after it.
      // A space ends the list, and what follows can be another argument.
      if ( / /.test( list ) ) return
      if ( list.split( "[" ).length !== list.split( "]" ).length || list.split( "\"" ).length % 2 === 0 ) return
      const direct = await run( engine, [ ...PROLOGUE, MARK, `P10 V${list}` ] )
      if ( failed( direct ) ) return
      // So can what follows a letter: 1.50X1F is 1.50, then X1F.
      if ( data( after( direct ) ).some( l => !/^V\S*$/.test( l ) ) ) return
      const want = data( after( direct ) ).flatMap( numbers )
      if ( !want.length || want.length > 400 ) return
      for ( const [ name, make ] of Object.entries( consumers ) ) {
        const out = await run( engine, [ ...PROLOGUE, ...make( list ) ] )
        let have = data( after( out ) ).map( l => l.replace( /^X/, "V" ) ).flatMap( numbers )
        if ( name === "write" ) have = have.slice( 0, want.length )
        if ( have.join() !== want.join() ) return `${engine.name} ${name}: P10 ${want.join().slice( 0, 120 )} | ${name} ${have.join().slice( 0, 120 )} ${out.filter( l => /F\d/.test( l ) ).join( " " )}`
      }
    },
  },
  // Lines do the same alone, in a procedure, in a taken branch, in a one-pass loop.
  block: {
    engines: [ "ts", "double" ],
    shrink: true,
    make: rnd => statements( rnd, 4, /^(G|A4|P10|P13)/ ),
    check: async ( lines, engine ) => {
      const plain = await run( engine, [ ...PROLOGUE, MARK, ...lines, ...READ ] )
      if ( failed( plain.filter( l => !/F5/.test( l ) ) ) ) return
      const forms = {
        procedure: [ "T10 L\"z\"", ...lines, "T0", "T11 R\"z\"" ], branch: [ "T9 A1", ...lines, "T0" ],
        otherwise: [ "T9 A0", "T1", ...lines, "T0" ], loop: [ "T9 V7", ...lines, "T0" ],
        nested: [ "T9 A1", "T10 L\"z\"", ...lines, "T0", "T11 R\"z\"", "T0" ],
      }
      for ( const [ name, form ] of Object.entries( forms ) ) {
        const d = compare( data( after( plain ) ), data( after( await run( engine, [ ...PROLOGUE, MARK, ...form, ...READ ] ) ) ), `${engine.name} in a ${name}` )
        if ( d ) return d
      }
    },
  },
  // Comments, spaces and blank lines are nothing.
  noise: {
    engines: [ "ts", "double" ],
    shrink: true,
    make: rnd => statements( rnd, 4, /^[AGPT]/ ),
    check: async ( lines, engine ) => {
      // Q30 writes random numbers.
      if ( lines.some( l => /[`;]|Q30|rand/.test( l ) || ( l.match( /"/g ) ?? [] ).length % 2 ) ) return
      const a = await run( engine, [ ...PROLOGUE, MARK, ...lines, "T0", "T0", ...READ ] )
      const b = await run( engine, [ ...PROLOGUE, MARK, ...lines.flatMap( l => [ "", `  ${l}  ; a "comment" V9`, "; G20 R0 V9", "   " ] ), "T0", "T0", ...READ ] )
      return compare( data( after( a ) ), data( after( b ) ), `${engine.name} with noise` )
    },
  },
  // P/S on a kernel or a table write the same cells the whole command would, and no others.
  box: {
    engines: [ "ts", "double" ],
    make: rnd => {
      const g = generator( rnd ), w = rnd.int( 2, 5 ), h = rnd.int( 2, 4 ), D = rnd.int( 0, 1 )
      const x = rnd.int( 0, w - 1 ), y = rnd.int( 0, h - 1 )
      const channels = D ? "2," : ""
      return [
        `G30 L"s" S${channels}${w},${h} V${rnd.times( 4, 20, () => rnd.int( -9, 9 ) ).join()} G1`, `G30 L"d" S${channels}${w},${h} V77 G1`,
        ( rnd.chance( 0.5 ) ? `G41 R"s" W"d" M"${rnd.pick( [ "k", "r", "m" ] )}" T${rnd.int( 0, 3 )}` : `G42 R"s" W"d" M"${rnd.pick( [ "r", "bs", "i" ] )}" F${rnd.int( 0, 1 )}` ) + ` D${D} E${g.options_( [ "0", "1", "2", "3" ] )}`,
        `P${x},${y} S${rnd.int( 1, w - x )},${rnd.int( 1, h - y )}`,
      ]
    },
    check: async ( lines, engine ) => {
      if ( lines.length !== 4 ) return
      // A command's box leaves the channels out; a read's has them.
      const [ s, d, command, box ] = lines
      const cut = / D1/.test( command ) ? box.replace( "P", "P0," ).replace( "S", "S2," ) : box
      const whole = await run( engine, [ ...PROLOGUE, s, d, command, MARK, `G10 R"d" ${cut}` ] )
      const part = await run( engine, [ ...PROLOGUE, s, d, `${command} ${box}`, MARK, `G10 R"d" ${cut}` ] )
      const rest = await run( engine, [ ...PROLOGUE, s, d, `${command} ${box}`, MARK, "P10 V$d" ] )
      if ( failed( whole.slice( PROLOGUE.length + 3 ) ) || failed( part ) ) return
      const e = compare( data( after( whole ) ), data( after( part ) ), `${engine.name} boxed` )
      if ( e ) return e
      const count = data( after( part ) ).flatMap( numbers ).length
      const cells = data( after( rest ) ).flatMap( numbers )
      const kept = cells.filter( v => v === 77 ).length
      if ( kept < cells.length - count ) return `${engine.name}: a box of ${count} changed ${cells.length - kept} cells`
    },
  },
  // Q combines what the command would have written.
  operator: {
    engines: [ "ts", "double" ],
    make: rnd => {
      const g = generator( rnd )
      const T = rnd.pick( [ "", "", " T\"UNorm8\"", " T\"Int8\"", " T\"Uint8\"" ] )
      const command = rnd.pick( [ `G40 R"bs" W"d" F${rnd.int( 0, 5 )} E${rnd.int( 0, 3 )} T0 M${g.small()},${g.small()}`, `G41 R"bs" W"d" M"k" E${rnd.int( 0, 3 )}`, "G42 R\"bs\" W\"d\" M\"r\" V0,9", `G20 R"d" V${rnd.times( 9, 9, () => rnd.pick( [ "0", "1", "2", "-1", "0.5", "3" ] ) ).join()}` ] )
      return [ `G30 L"d" S3,3${T} V${rnd.times( 9, 9, () => rnd.pick( [ "0", "1", "2", "-1", "0.5", "0.25" ] ) ).join()}`, command, g.operator().replace( "30", "31" ) ]
    },
    check: async ( lines, engine ) => {
      if ( lines.length !== 3 ) return
      const [ d, command, op ] = lines
      const one = await run( engine, [ ...PROLOGUE, d, command.replace( /( V[^ ]*)?$/, v => ` Q${op}${v}` ), MARK, "P10 V$d" ] )
      const two = await run( engine, [ ...PROLOGUE, d, "G30 L\"t\" S3,3", command.replace( "\"d\"", "\"t\"" ), `G20 R"d" Q${op} V$t`, MARK, "P10 V$d" ] )
      if ( failed( one ) || failed( two ) ) return
      return compare( data( after( one ) ), data( after( two ) ), `${engine.name} with Q` )
    },
  },
  // What P10 prints, printed again, is the same.
  print: {
    engines: [ "ts", "double", "float", "fixed" ],
    make: rnd => [ generator( rnd ).list() ],
    check: async ( [ list ], engine ) => {
      const [ line ] = data( after( await run( engine, [ ...PROLOGUE, MARK, `P10 V${list}` ] ) ) )
      // What follows a space can be another argument: V1 2.5e-1 is V1, then E-1.
      if ( !line || line.length > 4000 || !/^V\S*$/.test( line ) ) return
      const [ again ] = data( after( await run( engine, [ MARK, `P10 ${line}` ] ) ) )
      if ( again !== line && numbers( again ).join() !== numbers( line ).join() ) return `${engine.name}: first ${line.slice( 0, 150 )} | second ${again?.slice( 0, 150 )}`
    },
  },
  // Text taken apart and put together again is the same, however few places A41
  // had; A42 gives the size asked for; and a number written with D reads back.
  text: {
    engines: [ "ts", "double", "float", "fixed" ],
    make: rnd => {
      const piece = () => rnd.pick( [ "", "a", "b", "ab", "é", "☃x", "💡", ",", "-", " ", "x".repeat( 40 ), "12.5" ] )
      const text = rnd.times( 0, 12, piece ).join( "" ), size = rnd.int( 0, 20 )
      switch ( rnd.int( 0, 2 ) ) {
        case 0: {
          const at = rnd.pick( [ "", ",", "-", "a", "ab", "é", "💡", " ", "xx" ] )
          return [ `G30 L"w" T"Text" S${rnd.int( 1, 8 )}`, `A41 W"w" V"${text}" B"${at}" H"n"`, `A40 W"o" V$w[0>$n[0]] B"${at}"`, `P10 V${text ? "$o" : "$o,1"}`, `P10 V"${text}"${text ? "" : ",1"}` ]
        }
        case 1: return [ `A42 W"o" V"${text}" S${size} X${rnd.int( 0, 3 )} T${rnd.int( 0, 2 )} B"${rnd.pick( [ " ", "é", "-=", "☃💡a" ] )}"`, "A48 W\"n\" V$o", "P10 V$n", `P10 V${size}` ]
        default: {
          const places = rnd.int( 0, 3 ), number = ( rnd.int( -9999, 9999 ) / 10 ** places ).toFixed( places )
          return [ `A40 W"o" V${number} D${places}`, "A47 W\"n\" V$o", `A45 W"m" V$o B"${number.replace( /^-(0\.?0*)$/, "$1" )}"`, "P10 V$m[0],$n", `P10 V1,${number}` ]
        }
      }
    },
    check: async ( lines, engine ) => {
      const out = data( after( await run( engine, [ ...PROLOGUE, "G30 L\"o\" T\"Text\" S1", "G30 L\"n\" S1", MARK, ...lines ] ) ) )
      if ( out.length !== 2 ) return `${engine.name} text: ${out.length} answers`
      return compare( [ out[1] ], [ out[0] ], `${engine.name} text` )
    },
  },
  // The number types agree, but for precision. Small tame numbers only.
  precision: {
    engines: [ "float", "fixed" ],
    shrink: true,
    // Left out: what Q16.16 can't hold and then shows as more than a small error.
    // 1/3 in an M may land in the cell before, a range cut in parts (0:1/4) may
    // truncate to the integer below, a step such as .2 drifts over a long range,
    // and 5e-12 is 0.
    make: rnd => statements( rnd, 4, /^(G|P10|T|P13)(?!.*(1e|255|rand|0X|[∞∅]|fract|floor|ceil|round|mod|exp|pow|sqrt|log|div|near|Q\d|M\S*\/|:\S*\/|:[^:,\s]*:-?(\d*\.|\d+e|0[HJGI])|\de-))/i ),
    check: async ( lines, engine, all ) => {
      const program = [ ...PROLOGUE, MARK, ...lines, "T0", "T0", ...READ ]
      const a = await run( all.double, program ), b = await run( engine, program )
      const x = data( after( a ) ), y = data( after( b ) )
      if ( x.some( l => /[∞∅]|e[+]|\d{5}/i.test( l.replace( hexList, "" ) ) ) ) return
      for ( let i = 0; i < Math.max( x.length, y.length ); i++ ) {
        const [ p, q ] = [ x[i] ?? "", y[i] ?? "" ]
        const u = quantities( p ), v = quantities( q )
        const slack = engine.name === "fixed" ? 0.05 : 0.001
        // Storing in 8 or 4 bits drops the fraction, so 159 may be 158.998 and
        // then 158: hex may be one step off.
        if ( u.length !== v.length || u.some( ( { n, hex }, k ) => hex !== v[k].hex || Math.abs( n - v[k].n ) > ( hex ? 1 : slack * Math.max( 1, Math.abs( n ) ) ) ) )
          return `line ${i + 1}: double ${p.slice( 0, 150 )} | ${engine.name} ${q.slice( 0, 150 )}`
      }
    },
  },
}

// The same finding with other numbers and names is one finding.
const shape = ( law:string, detail:string, lines:string[] ) => `${law} ${detail.split( ":" )[0]} ` + lines.map( l =>
  l.replace( /"[^"]*"/g, "\"\"" ).replace( /-?[\d.]+/g, "9" ).replace( /9(,9)+/g, "9" ) ).join( "/" )

async function main() {
  buildHarness()
  const names = values.only?.split( "," ) ?? Object.keys( LAWS )
  const deadline = Date.now() + Number( values.seconds ) * 1000
  const seen = new Set<string>()
  const explained = explainedBy( loadKnown() )
  const tried:Record<string, number> = {}
  let count = 0
  console.log( `seed ${values.seed}` )
  await Promise.all( Array.from( { length: Number( values.lanes ) }, async ( _, lane ) => {
    const make = ( n:EngineName ) => new Engine( n, 8000, `-law${lane}` )
    const all:Engines = { ts: make( "ts" ), double: make( "double" ), float: make( "float" ), fixed: make( "fixed" ) }
    while ( Date.now() < deadline ) {
      const n = count++
      const rnd = new Random( Number( values.seed ) * 1000003 + n )
      const name = names[ n % names.length ], law = LAWS[name]
      const lines = law.make( rnd )
      if ( /Q\S*30|rand/i.test( lines.join( "\n" ) ) ) continue   // random numbers
      const engine = all[ rnd.pick( law.engines ) ]
      const check = async ( l:string[] ) => {
        const fair = law.shrink ? tidy( l.join( "\n" ) ) && l.every( x => /^\s*([AGPT]|$)/.test( x ) ) && !explained( l ) : !( l.length === 1 && explained( [ `P10 V${l[0]}` ] ) )
        return fair ? await law.check( l, engine, all ).catch( e => e instanceof Unfair ? undefined : `broke: ${e.message}` ) : undefined
      }
      tried[name] = ( tried[name] ?? 0 ) + 1
      const detail = await check( lines )
      if ( !detail ) continue
      const small = law.shrink ? await minimize( lines, async l => !!l.length && !!await check( l ), 120 ) : lines
      const now = await check( small ) ?? detail
      const key = shape( name, now, small )
      if ( seen.has( key ) ) continue
      seen.add( key )
      console.log( `\n[${name}] ${now}\n${small.map( l => "    " + l ).join( "\n" )}` )
    }
    Object.values( all ).forEach( e => e.stop() )
  } ) )
  console.log( `\n${count} programs (${Object.entries( tried ).map( ( [ k, n ] ) => `${n} ${k}` ).join( ", " )}), ${seen.size} findings.` )
  process.exitCode = seen.size ? 1 : 0
}

main().catch( error => { console.error( error ); process.exit( 2 ) } )
