import { readdirSync, readFileSync } from "fs"
import { resolve } from "path"
import { parse } from "yaml"
import { Commands, GGG } from "../ggg/Language"
import PrintCommands from "../gggpx/PrintCommands"
import { gggtxFlowCommands } from "../gggtx/gggtxCommands"
import { GXCommands } from "../ggggx/GXCommands"
import DocCommands from "../gggdx/DocCommands"
import gggsxCommands from "../gggsx/gggsxCommands"
import gggaxCommands from "../gggax/gggaxCommands"
import ParseData from "../ggg/ParseData"

//
// Human-authored conformance cases (cases/*.yaml). A case is one artifact wearing
// four hats: behavioural spec, per-feature documentation, runnable example, and
// cross-engine conformance test. See the design memory [ggg-conformance-yaml-concept].
//
// The cross-engine contract is the DECODED `values` stream compared within a
// single global epsilon (not raw bytes) — this smooths the C++ float vs TS double
// divergence that used to force `cxxSkip`. Byte `expected` is an opt-in per-case
// exactness check, only where the formatting itself is the thing under test.
//

export const EPSILON = 1e-4

export type Subsystem = "gggpx" | "gggtx" | "ggggx" | "gggdx" | "gggsx" | "gggax"

// One host push into a gggsx source, applied just before the poll at `at`
// (which must be one of the case's polls). `bytes` is hex ("01 02 ff",
// whitespace ignored), decoded with the bound stream's encoding; `text` is
// decimal text; `end` marks the source finished after any data.
export type StreamPush = {
  at: number
  source: string
  bytes?: string
  text?: string
  end?: boolean
}

export type Case = {
  name: string          // stable id
  description: string   // documentation + spec sentence
  needs: Subsystem[]    // subsystem requirements (harness loading + C++ gating)
  tags: string[]        // soft curation / feature grouping
  program: string       // the example AND the conformance input
  values: number[]      // hand-authored ground-truth data stream (tolerance-compared)
  status: string        // control response: "OK" (default), "OZ", or "" (none);
                        // or, from a `statuses:` list, every response in order
                        // joined with commas ("OK,OK,OZ,OK")
  exact: boolean        // OPT-IN byte check: also assert the generated `expected`
                        // bytes match, where formatting itself is the test
  requiresFloat: boolean // fixed backends skip this case: it requires IEEE range
                         // or semantics that the configured fixed type cannot hold
  polls: number[]       // host clock times to call machine.poll() at, AFTER the
                        // program has run. Async procedures (T12) are fired by
                        // the host, so this is the only way the corpus can drive
                        // them -- and passing time explicitly is what keeps them
                        // deterministic. Empty for every non-async case.
  pushes: StreamPush[]  // host pushes into gggsx sources, interleaved with
                        // polls. Every source named here is offered to the
                        // program before it runs. Empty for most cases.
}

// Command sets keyed by subsystem requirement. `golden()` loads exactly the union
// declared by a case's `needs`, replacing the old hardcoded command bundle.
export const SUBSYSTEMS: Record<Subsystem, Commands> = {
  gggpx: PrintCommands,
  gggtx: gggtxFlowCommands,
  ggggx: GXCommands,
  gggdx: DocCommands,
  gggsx: gggsxCommands,
  gggax: gggaxCommands,
}

// Subsystems the C++ conformance machine provides (cxx test_ggg.cpp
// ConformanceMachine). A case compiles into conformance_cases.h iff its `needs`
// are all satisfied here — a genuine capability gap is the only reason a case is
// C++-excluded (replacing hand-typed `cxxSkip`).
export const CXX_SUBSYSTEMS: Subsystem[] = [ "gggpx", "gggtx", "ggggx", "gggdx", "gggsx", "gggax" ]

// Commands the TS reference has but the C++ port does not yet. A case whose
// program uses one is C++-excluded until the port lands; this is a capability
// gap like an unsatisfied `need`, just one command wide. Empty it as commands
// are ported.
// Commands the C++ port does not have yet; a case using one runs in TS only.
export const CXX_MISSING_COMMANDS: string[] = []

// The first token of every program line is its command code.
export function commandsIn( program: string ): Set<string> {
  const used = new Set<string>()
  for ( const line of program.split( "\n" ) ) {
    const first = line.trim().split( /\s+/ )[0]
    if ( first ) used.add( first )
  }
  return used
}

// Why a case cannot run in C++, or undefined when it can.
export function cxxExclusion( c: Case ): string | undefined {
  const needs = c.needs.filter( n => !CXX_SUBSYSTEMS.includes( n ) )
  if ( needs.length ) return `needs [${needs.join( ", " )}]`
  const missing = [ ...commandsIn( c.program ) ].filter( cmd => CXX_MISSING_COMMANDS.includes( cmd ) )
  if ( missing.length ) return `not yet in C++: ${missing.join( ", " )}`
  return undefined
}

export function cxxSupported( c: Case ): boolean {
  return cxxExclusion( c ) === undefined
}

const casesDir = resolve( __dirname, "../../cases" )

// Glob cases/*.yaml (sorted by filename for stable order) and flatten every
// document list into one corpus.
export function loadCases(): Case[] {
  const files = readdirSync( casesDir ).filter( f => f.endsWith( ".yaml" ) ).sort()
  const out: Case[] = []
  for ( const file of files ) {
    const docs = parse( readFileSync( resolve( casesDir, file ), "utf8" ) )
    if ( !Array.isArray( docs ) ) continue
    for ( const raw of docs ) out.push( validateCase( raw, file ) )
  }
  return out
}

function validateCase( raw: any, file: string ): Case {
  const where = `${file}: ${raw?.name ?? "(unnamed)"}`
  if ( !raw || typeof raw.name !== "string" ) throw new Error( `${where}: missing name` )
  if ( typeof raw.program !== "string" ) throw new Error( `${where}: missing program` )
  if ( !Array.isArray( raw.values ) ) throw new Error( `${where}: missing values[]` )
  const needs: Subsystem[] = raw.needs ?? []
  for ( const n of needs ) {
    if ( !( n in SUBSYSTEMS ) ) throw new Error( `${where}: unknown need "${n}"` )
  }
  return {
    name: raw.name,
    description: raw.description ?? "",
    needs,
    tags: raw.tags ?? [],
    // YAML block scalars (program: |) carry a trailing newline; programs are
    // authored without one, so drop a single trailing newline.
    program: raw.program.replace( /\n$/, "" ),
    values: raw.values.map( Number ),
    status: statusFrom( raw, where ),
    exact: raw.exact === true,
    requiresFloat: raw.requiresFloat === true,
    polls: Array.isArray( raw.polls ) ? raw.polls.map( Number ) : [],
    pushes: pushesFrom( raw, where ),
  }
}

//
function outputArgs( line:string ) {
  const args:string[] = []
  let arg = ""
  let quoted = false
  let escaped = false
  for ( const char of line ) {
    if ( escaped ) {
      arg += char
      escaped = false
      continue
    }
    if ( quoted && char === GGG.Escape ) {
      arg += char
      escaped = true
      continue
    }
    if ( char === GGG.Quote ) {
      arg += char
      quoted = !quoted
      continue
    }
    if ( !quoted && char === GGG.Comment ) break
    if ( !quoted && /\s/.test( char ) ) {
      if ( arg ) args.push( arg )
      arg = ""
      continue
    }
    arg += char
  }
  if ( arg ) args.push( arg )
  return args
}

// Decode a rendered output back into its value stream + control responses by
// tokenizing the GGG line with quoted-string and comment awareness. Only a
// numeric value slot (V Value) carries conformance data; quoted V strings such
// as D2 examples are metadata and must not leak their contents into the stream.
//
export function decodeOutput( text: string ): { values: number[], statuses: string[] } {
  const values: number[] = []
  const statuses: string[] = []
  for ( const line of text.split( "\n" ) ) {
    if ( line === "" ) continue
    if ( line[0] === GGG.Okay ) {
      // Canonicalize the return to OK / OZ so a case's abstract status compares
      // cleanly regardless of the echoed O<id> or any comment. Failure is
      // signalled by an F<code> arg (before the comment), not by the id.
      const failed = outputArgs( line ).some( a => a[0] === GGG.Failure )
      statuses.push( failed ? "OZ" : "OK" )
      continue
    }
    for ( const arg of outputArgs( line ) ) {
      if ( arg.length < 2 ) continue
      // A backtick string runs to the end of the line: nothing after it is
      // another arg (T-13 V`P10 V1 carries "P10 V1" as text, not a value).
      if ( arg[1] === GGG.StringToEOL ) break
      if ( arg[0] !== GGG.Value ) continue          // value slot only
      if ( arg[1] === GGG.Quote || arg[1] === GGG.StringToEOL ) continue
      for ( const piece of arg.slice( 1 ).split( "," ) ) {
        if ( piece === "" ) continue
        // Hex forms (0X, and the 0G/0I/0H/0J lists G10 E emits) go through the
        // language's own value parser; everything else stays a plain decimal.
        if ( /^-?0[GHIJX]/i.test( piece ) ) {
          for ( const p of ParseData( piece )[0] ) if ( typeof p === "number" ) values.push( p )
          continue
        }
        const n = parseFloat( piece )
        if ( !Number.isNaN( n ) ) values.push( n )
      }
    }
  }
  return { values, statuses }
}

function pushesFrom( raw: any, where: string ): StreamPush[] {
  if ( raw.pushes === undefined ) return []
  if ( !Array.isArray( raw.pushes ) ) throw new Error( `${where}: pushes must be a list` )
  const polls = Array.isArray( raw.polls ) ? raw.polls.map( Number ) : []
  return raw.pushes.map( ( p: any ) => {
    const push: StreamPush = { at: Number( p.at ), source: String( p.source ) }
    if ( !polls.includes( push.at ) ) throw new Error( `${where}: push at ${p.at} is not one of the polls` )
    if ( p.bytes !== undefined ) {
      const hex = String( p.bytes ).replace( /\s+/g, "" )
      if ( !/^([0-9a-fA-F]{2})*$/.test( hex ) ) throw new Error( `${where}: push bytes must be hex pairs` )
      push.bytes = hex
    }
    if ( p.text !== undefined ) push.text = String( p.text )
    if ( p.end ) push.end = true
    if ( push.bytes !== undefined && push.text !== undefined ) throw new Error( `${where}: a push has bytes or text, not both` )
    return push
  } )
}

// `status` is one response every control line must equal; `statuses` lists each
// response in order, for a failure case that needs setup lines answering OK
// first. Both collapse into one string: a list is joined with commas.
function statusFrom( raw: any, where: string ): string {
  if ( raw.statuses !== undefined ) {
    if ( raw.status !== undefined ) throw new Error( `${where}: give status or statuses, not both` )
    if ( !Array.isArray( raw.statuses ) || raw.statuses.length < 2 )
      throw new Error( `${where}: statuses must list two or more responses` )
    return raw.statuses.map( String ).join( "," )
  }
  return raw.status ?? "OK"
}

// Whether decoded control responses satisfy a case's status (see statusFrom).
export function statusMatches( status: string, statuses: string[] ): boolean {
  if ( status === "" ) return statuses.length === 0
  if ( status.includes( "," ) ) return statuses.join( "," ) === status
  return statuses.length > 0 && statuses.every( s => s === status )
}

export function valuesMatch( a: number[], b: number[], eps: number = EPSILON ): boolean {
  if ( a.length !== b.length ) return false
  for ( let i = 0; i < a.length; i++ ) {
    if ( Math.abs( a[i] - b[i] ) > eps ) return false
  }
  return true
}
