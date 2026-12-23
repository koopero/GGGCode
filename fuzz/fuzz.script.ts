//
// The fuzzer's command line. See fuzz/README.md.
//
import { spawn } from "child_process"
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "fs"
import { join } from "path"
import { parseArgs } from "util"
import { buildHarness, Engine, EngineName, outDir } from "./engines"
import { Finding, Judge, symptom } from "./oracle"
import { EPILOGUE, Generator, PROLOGUE, Random } from "./generate"
import { explainedBy, loadKnown } from "./known"
import { minimize } from "./minimize"

const { values } = parseArgs( { options: {
  seed: { type: "string", default: String( Date.now() % 1e9 ) },
  runs: { type: "string", default: "5000" },
  seconds: { type: "string" },
  hostile: { type: "string", default: "0.03" },
  timeout: { type: "string", default: "4000" },
  only: { type: "string" },             // comma list of finding kinds to look for
  known: { type: "boolean", default: false },  // replay known.yaml and stop
  all: { type: "boolean", default: false },    // report what known.yaml explains too
  junk: { type: "boolean", default: false },   // compare malformed lines too
  jobs: { type: "string", default: "1" },
  engines: { type: "string", default: "double,float,fixed" },
} } )

const POLLS = 4
const wrap = ( lines:string[] ) => [ ...PROLOGUE, ...lines, ...EPILOGUE ].join( "\n" )

// Two minimised divergences of the same shape are taken for the same bug.
const shape = ( lines:string[] ) => lines.join( " / " )
  .replace( /"[^"]*"/g, "\"s\"" ).replace( /\$\w+/g, "$$s" ).replace( /\d+(\.\d+)?/g, "9" )

// Run shards side by side, each on its own seed, and merge what they find.
async function shards( jobs:number ) {
  buildHarness()
  const seed = Number( values.seed )
  const args = process.argv.slice( 2 ).filter( ( a, i, all ) => !/^--(jobs|seed)/.test( a ) && !/^--(jobs|seed)$/.test( all[i - 1] ?? "" ) )
  const merged = new Map<string, any>()
  await Promise.all( Array.from( { length: jobs }, ( _, i ) => new Promise<void>( done => {
    const child = spawn( process.execPath, [ "--import", "tsx", __filename, ...args, "--seed", String( seed + i ) ], { stdio: [ "ignore", "ignore", "inherit" ] } )
    child.on( "close", () => {
      const path = join( outDir, `findings-${seed + i}.json` )
      if ( existsSync( path ) ) {
        for ( const f of JSON.parse( readFileSync( path, "utf8" ) ) ) {
          const twin = merged.get( f.signature )
          if ( !twin ) merged.set( f.signature, f )
          else {
            twin.count += f.count
            if ( f.lines.join( "\n" ).length < twin.lines.join( "\n" ).length ) Object.assign( twin, { ...f, count: twin.count } )
          }
        }
      } else console.error( `shard ${i} (seed ${seed + i}) left no report` )
      done()
    } )
  } ) ) )
  const all = [ ...merged.values() ].sort( ( a, b ) => a.kind.localeCompare( b.kind ) || b.count - a.count )
  for ( const f of all ) print( f )
  const path = join( outDir, "findings.json" )
  writeFileSync( path, JSON.stringify( all, null, 2 ) + "\n" )
  console.log( `\n${all.length} distinct findings from ${jobs} shards. Wrote ${path}` )
  process.exitCode = all.length ? 1 : 0
}

const print = ( f:{ kind:string, engine:string, count:number, detail:string, lines:string[] } ) =>
  console.log( `\n[${f.kind}] ${f.engine} x${f.count}: ${f.detail}\n${f.lines.map( l => "    " + JSON.stringify( l ).slice( 1, -1 ).replace( /\\"/g, "\"" ) ).join( "\n" )}` )

// Replay known.yaml. Fails when an entry no longer shows its bug, so a fix and
// the list stay in step.
async function replay() {
  buildHarness()
  const known = loadKnown()
  let fixed = 0
  await Promise.all( [ 0, 1, 2, 3 ].map( async lane => {
    const judge = new Judge( new Engine( "ts", 3000, `-known${lane}` ), [ new Engine( "double", 3000, `-known${lane}` ) ], true )
    for ( let i = lane; i < known.length; i += 4 ) {
      judge.cxx[0].stop()                    // UBSan reports a place once per process
      const found = await judge.check( known[i].program, 0 )
      const shown = found.some( f => f.kind === known[i].expect )
      if ( !shown ) fixed++
      console.log( `${shown ? "still there" : "NOT SHOWN  "}  ${known[i].severity.padEnd( 6 )} ${known[i].side.padEnd( 4 )} ${known[i].id}` )
    }
    judge.ts.stop()
    judge.cxx[0].stop()
  } ) )
  console.log( `\n${known.length - fixed} of ${known.length} known bugs still there.` )
  process.exitCode = fixed ? 1 : 0
}

async function main() {
  if ( values.known ) return replay()
  if ( Number( values.jobs ) > 1 ) return shards( Number( values.jobs ) )
  buildHarness()
  mkdirSync( outDir, { recursive: true } )
  const seed = Number( values.seed )
  const engines = values.engines!.split( "," ) as EngineName[]
  const explained = values.all ? () => false : explainedBy( loadKnown() )
  const make = ( timeout:number, tag:string ) => new Judge( new Engine( "ts", timeout, tag ), engines.map( e => new Engine( e, timeout, tag ) ), values.junk, explained )
  // Shrinking a hang waits out the timeout at every step, so it gets a short one.
  const judge = make( Number( values.timeout ), "" ), checker = make( 1000, "-min" )
  const kinds = values.only?.split( "," )
  const seen = new Map<string, { finding:Finding, lines:string[], count:number, run:number }>()
  const raw = new Map<string, number>()
  const deadline = values.seconds ? Date.now() + Number( values.seconds ) * 1000 : Infinity
  const runs = values.seconds ? Infinity : Number( values.runs )

  console.log( `seed ${seed}` )
  let run = 0
  for ( ; run < runs && Date.now() < deadline; run++ ) {
    // Each run has its own seed, so any one can be replayed without the rest.
    const lines = new Generator( new Random( seed * 1000003 + run ), { hostile: Number( values.hostile ) } ).program()
    for ( const finding of await judge.check( wrap( lines ), POLLS ) ) {
      if ( kinds && !kinds.includes( finding.kind ) ) continue
      const known = seen.get( finding.signature )
      if ( known ) { known.count++; continue }
      // A hang costs a full timeout per check: shrink it less.
      const same = async ( next:string[] ) => ( await checker.checkOne( finding.engine, wrap( next ), POLLS, finding.kind === "ub" ) )
        .some( f => f.signature === finding.signature && ( f.kind !== "diverge" || symptom( f.detail ) === symptom( finding.detail ) ) )
      const small = await minimize( lines, same, finding.kind === "hang" ? 25 : finding.kind === "ub" ? 80 : 300 )
      let signature = finding.signature
      let detail = finding.detail
      if ( finding.kind === "diverge" ) {
        signature = `diverge ${shape( small )}`
        detail = ( await checker.check( wrap( small ), POLLS ) ).find( f => f.kind === "diverge" )?.detail ?? detail
      }
      const twin = seen.get( signature )
      if ( twin ) { twin.count++; continue }
      seen.set( signature, { finding: { ...finding, signature, detail }, lines: small, count: 1, run } )
      raw.set( finding.kind, ( raw.get( finding.kind ) ?? 0 ) + 1 )
      print( { ...finding, detail, count: 1, lines: small } )
    }
  }
  for ( const j of [ judge, checker ] ) for ( const e of [ j.ts, ...j.cxx ] ) e.stop()

  const report = [ ...seen.values() ].map( ( { finding, lines, count, run } ) => ( { ...finding, count, run, program: [ ...PROLOGUE, ...lines ].join( "\n" ), lines } ) )
  const path = join( outDir, `findings-${seed}.json` )
  writeFileSync( path, JSON.stringify( report, null, 2 ) + "\n" )
  console.log( `\n${run} programs, ${seen.size} distinct findings (${[ ...raw ].map( ( [ k, n ] ) => `${n} ${k}` ).join( ", " ) || "none"}). Wrote ${path}` )
  process.exitCode = seen.size ? 1 : 0
}

main().catch( error => { console.error( error ); process.exit( 2 ) } )
