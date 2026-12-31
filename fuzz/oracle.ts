//
// What counts as a bug. Everything here is a promise the docs make: a program
// can't crash or hang the machine, hooks don't throw, and both engines decode
// to the same values (README "Limits", docs/runtime.md).
//
import { Engine, Result } from "./engines"
import { EPILOGUE, PROLOGUE } from "./generate"
import ParseData from "../ts/ggg/ParseData"

export type Kind = "crash" | "ub" | "hang" | "throw" | "self" | "diverge"
export type Finding = { kind:Kind, engine:string, signature:string, detail:string }

// One output line without its comment, split at spaces outside strings.
function words( line:string ):string[] {
  const out:string[] = []
  let word = "", quoted = false, escaped = false
  for ( const char of line ) {
    if ( quoted ) {
      word += char
      if ( escaped ) escaped = false
      else if ( char === "\\" ) escaped = true
      else if ( char === "\"" ) quoted = false
      continue
    }
    if ( char === ";" ) break
    if ( char === "`" ) return [ ...out, line.slice( line.indexOf( word + "`" ) ) ]
    if ( char === "\"" ) quoted = true
    if ( char === " " ) { if ( word ) out.push( word ); word = ""; continue }
    word += char
  }
  if ( word ) out.push( word )
  return out
}

const numberWord = /^([A-Z])((?:[-+.0-9eE,∞∅])+|0[GHIJX][0-9a-f]*)$/

export const plainNumber = ( text:string ) => text === "∅" ? NaN : Number( text.replace( "∞", "Infinity" ) )

function numbersOf( text:string ):number[] {
  if ( /^0[GHIJX]/.test( text ) ) return ParseData( text )[0] as number[]
  return text.split( "," ).map( plainNumber )
}

// C++ prints 6 significant digits; hex-list output is quantised by up to one step.
function close( a:number, b:number, hex:boolean ) {
  if ( Object.is( a, b ) || a === b ) return true
  if ( Number.isNaN( a ) || Number.isNaN( b ) ) return false
  return Math.abs( a - b ) <= Math.max( hex ? 1.01 : 1e-6, 2e-5 * Math.max( Math.abs( a ), Math.abs( b ) ) )
}

// Quoted text may hold numbers a program wrote there, with C++'s 6 digits.
const roughText = ( word:string ) => word.replace( /\d+\.\d+(e[-+]?\d+)?|\d+e[-+]?\d+|\d{7,}/gi, n => Number( n ).toPrecision( 5 ) )

const linesOf = ( out:string ) => out.split( "\n" ).map( words ).filter( w => w.length )

// Undefined when equal, else a short account of the first difference.
export function difference( a:string, b:string ):string | undefined {
  const x = linesOf( a ), y = linesOf( b )
  for ( let i = 0; i < Math.max( x.length, y.length ); i++ ) {
    const p = x[i], q = y[i]
    const report = `line ${i + 1}: ts ${p ? p.join( " " ).slice( 0, 160 ) : "(nothing)"} | c++ ${q ? q.join( " " ).slice( 0, 160 ) : "(nothing)"}`
    if ( !p || !q || p.length !== q.length ) return report
    for ( let j = 0; j < p.length; j++ ) {
      if ( p[j] === q[j] ) continue
      if ( p[j].includes( "\"" ) && roughText( p[j] ) === roughText( q[j] ) ) continue
      const m = p[j].match( numberWord ), n = q[j].match( numberWord )
      if ( !m || !n || m[1] !== n[1] ) return report
      const u = numbersOf( m[2] ), v = numbersOf( n[2] )
      const hex = /^0[GHIJ]/.test( m[2] )
      if ( u.length !== v.length || u.some( ( value, k ) => !close( value, v[k], hex ) ) ) return report
    }
  }
}

function crashSignature( log:string ) {
  const summary = log.match( /SUMMARY: \w+: (.*)/ )?.[1]
  const thrown = log.match( /terminating due to uncaught exception of type (.*)/ )?.[1]
  const frame = log.match( /#\d+ 0x\w+ in (ggg::[\w:~]+)/ )?.[1] ?? ""
  const js = log.match( /(FATAL ERROR: .*|unhandledRejection: .*)/ )?.[1]
  return ( thrown ?? js ?? summary?.replace( /\/\S*\//g, "" ) ?? "died without a report" ) + ( frame ? ` in ${frame}` : "" )
}

// Everything wrong with one engine's run on its own.
export function inspect( name:string, r:Result ):Finding[] {
  // The three C++ builds share their code, so a bug in it is one finding.
  const side = name === "ts" ? "ts" : "c++"
  if ( r.state === "hang" ) return [ { kind: "hang", engine: name, signature: `hang ${side}`, detail: "no reply before the timeout" } ]
  if ( r.state === "crash" ) {
    const s = crashSignature( r.log )
    return [ { kind: "crash", engine: name, signature: `crash ${side} ${s}`, detail: s } ]
  }
  const found:Finding[] = []
  for ( const line of r.log.split( "\n" ) ) {
    const ub = line.match( /([\w./]+\.h):(\d+):\d+: runtime error: (.*)/ )
    if ( ub ) {
      const place = `${ub[1].split( "/" ).pop()}:${ub[2]}`
      found.push( { kind: "ub", engine: name, signature: `ub ${place}`, detail: `${place} ${ub[3]}` } )
    } else if ( /^throw: / .test( line ) ) {
      found.push( { kind: "throw", engine: name, signature: line.replace( /\d+/g, "N" ), detail: line } )
    } else if ( /^(split|proto|reset|limits): /.test( line ) ) {
      found.push( { kind: "self", engine: name, signature: `${side} ${line.replace( /\d+/g, "N" )}`, detail: line } )
    }
  }
  return found
}

// Programs whose output the engines don't promise to match: the D commands
// describe each engine's own metadata, Q30 and rand write random
// numbers, and G13 shows a buffer on a display only TS has.
export const comparable = ( program:string ) => !/(^|\n)\s*(D|G13\b)|Q\S*30|rand/i.test( program )

// Every line starts with a command word. The engines also differ on lines that are no command at all; that is one known
// finding, and left in it swamps the rest (see --junk).
export const tidy = ( program:string ) => program.split( "\n" ).every( line =>
  !line.trim() || /^\s*[A-Z]-?\d+(\s|$)/i.test( line ) )

// The kind of difference, without its numbers and names.
export const symptom = ( detail:string ) => detail.replace( /^line \d+: /, "" )
  .replace( /"(\\.|[^"\\])*"/g, "\"\"" ).replace( /[-+.\d,e]+/g, "#" )

const fixed = new Set( [ ...PROLOGUE, ...EPILOGUE ] )

export class Judge {
  constructor( readonly ts:Engine, readonly cxx:Engine[], readonly junk = false,  // compare every program, fair or not
    // Programs whose differences a known bug explains.
    readonly explained:( lines:string[] ) => boolean = () => false ) {}

  // Leaves out what would bury new findings: malformed lines, programs a known
  // bug explains, runs that hit a limit or a full queue (TS ends the whole
  // program there, and C++, which reads a stream, goes on with the host's next
  // line), and output the harness cut at 8 MB. An F9 that only refuses its own
  // command is no limit.
  private fair( program:string, out:string ) {
    return tidy( program ) && !/ F2\b| F9\b(?!; (unknown storage|not text|text too long|text and numbers|a buffer holds text|unknown side))/.test( out ) && !this.explained( program.split( "\n" ).filter( l => !fixed.has( l ) ) )
  }

  // One engine on its own: enough to look for a finding that names it.
  async checkOne( engine:string, program:string, polls:number, fresh = false ):Promise<Finding[]> {
    const e = [ this.ts, ...this.cxx ].find( e => e.name === engine )
    if ( e ) return inspect( engine, await e.run( program, polls, fresh ) )
    return new Judge( this.ts, this.cxx.filter( e => e.name === "double" ), this.junk, this.explained ).check( program, polls )
  }

  async check( program:string, polls:number ):Promise<Finding[]> {
    const [ a, ...others ] = await Promise.all( [ this.ts, ...this.cxx ].map( e => e.run( program, polls ) ) )
    const found = [ a, ...others ].flatMap( ( r, i ) => inspect( [ this.ts, ...this.cxx ][i].name, r ) )
    // Only the double build is held to the reference's numbers.
    const at = this.cxx.findIndex( e => e.name === "double" )
    const b = others[at]
    if ( b && a.state === "ok" && b.state === "ok" && comparable( program ) && Math.max( a.out.length, b.out.length ) < 8 << 20 && ( this.junk || this.fair( program, a.out + b.out ) ) ) {
      const detail = difference( a.out, b.out )
      if ( detail ) found.push( { kind: "diverge", engine: "ts/double", signature: "diverge", detail } )
    }
    return found
  }
}
