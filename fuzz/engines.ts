//
// The two engines as killable child processes behind one interface.
//
import { ChildProcess, spawn, spawnSync } from "child_process"
import { existsSync, mkdirSync, readFileSync, statSync, readdirSync } from "fs"
import { join, resolve } from "path"

export const root = resolve( __dirname, ".." )
export const outDir = resolve( root, "dist/fuzz" )

export type EngineName = "ts" | "double" | "float" | "fixed"

export type Result = {
  // ok: replied. crash: the process died. hang: no reply in time.
  state:"ok" | "crash" | "hang"
  out:string
  // Sanitizer reports (C++), thrown hooks and self-checks (TS).
  log:string
}

function newest( dir:string ):number {
  return Math.max( ...readdirSync( dir, { withFileTypes: true } ).map( e =>
    e.isDirectory() ? newest( join( dir, e.name ) ) : statSync( join( dir, e.name ) ).mtimeMs ) )
}

// Compile harness.cpp when a header is newer than the binary.
export function buildHarness():string {
  mkdirSync( outDir, { recursive: true } )
  const binary = join( outDir, "harness" )
  const source = resolve( __dirname, "harness.cpp" )
  const include = resolve( root, "cxx/include" )
  if ( existsSync( binary ) && statSync( binary ).mtimeMs > Math.max( newest( include ), statSync( source ).mtimeMs ) ) return binary
  console.log( "Building the C++ harness with sanitizers..." )
  const result = spawnSync( process.env.CXX || "c++", [
    "-std=c++17", "-O1", "-ffp-contract=off",   // round each step, as JavaScript does
    "-g", "-fno-omit-frame-pointer",
    "-fsanitize=address,undefined,float-cast-overflow",
    // Memory errors are fatal. UB is logged and the program goes on, so one
    // common cast doesn't hide what comes after it.
    "-I", include, source, "-o", binary,
  ], { encoding: "utf8" } )
  if ( result.status !== 0 ) throw new Error( `harness build failed:\n${result.stderr}` )
  return binary
}

export class Engine {
  private child?:ChildProcess
  private buffer = Buffer.alloc( 0 )
  private wake?:() => void
  private exited = false
  private served = 0
  private stderr = ""
  private readonly logPath:string

  constructor( readonly name:EngineName, readonly timeout = 4000, tag = "" ) {
    this.logPath = join( outDir, `${name}${tag}-${process.pid}.log` )
  }

  private start() {
    this.buffer = Buffer.alloc( 0 )
    this.exited = false
    this.served = 0
    this.stderr = ""
    const child = this.name === "ts"
      ? spawn( process.execPath, [ "--max-old-space-size=1024", "--import", "tsx", resolve( __dirname, "tsWorker.script.ts" ) ], { cwd: root } )
      : spawn( join( outDir, "harness" ), [ this.name, this.logPath ], {
        env: { ...process.env,
          ASAN_OPTIONS: "detect_leaks=0:max_allocation_size_mb=512:hard_rss_limit_mb=2048",
          UBSAN_OPTIONS: "print_stacktrace=0" },
      } )
    this.child = child
    child.stdout!.on( "data", d => { this.buffer = Buffer.concat( [ this.buffer, d ] ); this.wake?.() } )
    child.stderr!.on( "data", d => { this.stderr = ( this.stderr + d ).slice( -20000 ) } )
    child.stdin!.on( "error", () => undefined )
    child.on( "close", () => { if ( this.child === child ) { this.exited = true; this.wake?.() } } )
  }

  stop() {
    const child = this.child
    this.child = undefined
    child?.kill( "SIGKILL" )
  }

  // `fresh` runs in a new process: UBSan reports each place in the code once
  // per process, so a repeat check needs one.
  async run( program:string, polls = 0, fresh = false ):Promise<Result> {
    // Neither machine frees its registers, so a long-lived child only grows.
    if ( fresh || this.served > 1500 ) this.stop()
    if ( !this.child || this.exited ) this.start()
    // The first run of a TS child includes loading it.
    const limit = this.timeout + ( this.served === 0 && this.name === "ts" ? 8000 : 0 )
    this.served++
    const body = Buffer.from( program, "utf8" )
    this.child!.stdin!.write( Buffer.concat( [ Buffer.from( `${body.length} ${polls}\n` ), body ] ) )

    const deadline = Date.now() + limit
    for (;;) {
      const eol = this.buffer.indexOf( 10 )
      if ( eol >= 0 ) {
        const [ a, b ] = this.buffer.subarray( 0, eol ).toString().split( " " ).map( Number )
        if ( this.buffer.length >= eol + 1 + a + b ) {
          const at = eol + 1
          const out = this.buffer.subarray( at, at + a ).toString( "utf8" )
          const log = this.buffer.subarray( at + a, at + a + b ).toString( "utf8" )
          this.buffer = this.buffer.subarray( at + a + b )
          return { state: "ok", out, log }
        }
      }
      if ( this.exited ) {
        const file = this.name !== "ts" && existsSync( this.logPath ) ? readFileSync( this.logPath, "utf8" ) : ""
        this.child = undefined
        return { state: "crash", out: "", log: file + this.stderr }
      }
      const left = deadline - Date.now()
      if ( left <= 0 ) {
        this.stop()
        return { state: "hang", out: "", log: "" }
      }
      await new Promise<void>( done => {
        const timer = setTimeout( done, left )
        this.wake = () => { clearTimeout( timer ); done() }
      } )
      this.wake = undefined
    }
  }
}
