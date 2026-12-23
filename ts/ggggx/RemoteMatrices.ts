import { EventEmitter } from "../common/events"
import { isFunction, isNumber } from "../common/util"
import Format from "../ggg/Format"
import { GGG, Token } from "../ggg/Language"
import Machine from "../ggg/Machine"
import Matrix from "../ggg/Matrix"
import ParseLine from "../ggg/ParseLine"
import { Runner, RunResult } from "../stream/Runner"
import { GXCommandNames } from "./GXLanguage"
import { MatrixReadCode } from "./MatrixRead"

//
// RemoteMatrices: keep matrices on a local Machine in step with a remote one.
//
// Everything rides on one property of the ggggx commands: their answers are
// replayable. G1 lists each buffer as a G30 header, G10 reads one back as G20
// writes, and G25 reports what changed as G30/G20 lines. So mirroring a buffer
// is running the remote's answer on the local machine, and pushing one is
// sending the local buffer's own read code. The remote is whatever the Runner
// talks to: a serial port, a WebSocket, or another Machine in-process.
//
// Sync is one-way per matrix: whoever owns a buffer is its source of truth.
// pull() and watch() copy remote -> local, push() copies local -> remote.
// Nothing merges edits made on both sides.
//
// Replayed lines are rewritten so R names the local buffer (see `map`), and L is
// dropped, so several remotes can be mirrored on one machine without their
// register names or indexes colliding. Only G30 and G20 lines are ever replayed.
//

export type MatrixKey = string | number

// One buffer as G1 lists it.
export type MatrixSpec = {
  index: number
  name: string
  dim: number[]
  storage: string
}

// Remote buffer -> local register. An object is keyed by the remote name or
// index (as a string); a function gets the remote spec. Unmapped buffers keep
// their remote name, or their index if unnamed.
export type RemoteMatricesMap =
  Record<string, MatrixKey> |
  ( ( spec: MatrixSpec ) => MatrixKey | undefined )

export type RemoteMatricesOptions = {
  runner: Runner
  machine: Machine          // the local machine (needs the ggggx commands)
  map?: RemoteMatricesMap
  timeout?: number          // per command, ms (Runner's default is 1000)
}

export type PollResult = {
  key: MatrixKey            // remote key, as given
  local: MatrixKey          // the local register it lands in
  lines: string[]           // what was replayed locally, after rewriting
  header: boolean           // the poll restated the buffer's header
  matrix?: Matrix           // the local buffer
}

const { MatrixList, MatrixInit, MatrixRead, MatrixWrite, MatrixWatch } = GXCommandNames
const REPLAYABLE: string[] = [ MatrixInit, MatrixWrite ]

// R<n> for an index, R"name" for a name.
export function registerRef( key: MatrixKey ): string {
  if ( isNumber( key ) ) return `${GGG.Register}${key}`
  const escaped = String( key ).replace( /[\\"]/g, c => GGG.Escape + c )
  return `${GGG.Register}${GGG.Quote}${escaped}${GGG.Quote}`
}

// Rewrite one G30/G20 line to address `ref`: R is replaced, L dropped, every
// other argument kept byte for byte. Anything else (comments, other commands,
// the G-1 list opener) gives null. `rank` is how many axes the buffer being
// written has: G30 leaves an axis S doesn't mention alone, so a header with
// fewer has to say that the rest are 1.
export function rewriteLine( line: string, ref: string, rank: number = 0 ): string | null {
  const [ token ] = ParseLine( line ) as [ Token, string ]
  if ( !token || !token.command || !REPLAYABLE.includes( token.command ) ) return null
  const source = token.source || line
  const args: string[] = []
  for ( const arg of token.args || [] ) {
    if ( arg.code === GGG.Alias ) continue
    if ( arg.code === GGG.Register ) {
      args.push( ref )
      continue
    }
    const sizes = arg.code === GGG.Size && Array.isArray( arg.data ) ? arg.data.length : rank
    const { col, len } = arg as { col?: number, len?: number }
    args.push( col && len ? source.substr( col - 1, len ) : Format( arg ) )
    if ( sizes < rank ) args[ args.length - 1 ] += ",1".repeat( rank - sizes )
  }
  return [ token.command, ...args ].join( " " )
}

// Read a G30 line back into a spec.
export function parseSpec( line: string ): MatrixSpec | null {
  const [ token ] = ParseLine( line ) as [ Token, string ]
  if ( !token || token.command !== MatrixInit ) return null
  const spec: MatrixSpec = { index: -1, name: "", dim: [], storage: "" }
  for ( const arg of token.args || [] ) {
    const data = ( arg.data || [] ) as any[]
    switch ( arg.code ) {
      case GGG.Register: spec.index = Number( data[0] ); break
      case GGG.Alias:    spec.name = String( data[0] ?? "" ); break
      case GGG.Size:     spec.dim = data.map( Number ); break
      case GGG.Storage:  spec.storage = String( data[0] ?? "" ); break
    }
  }
  return spec
}

// The buffer a G20 line writes, by index.
function writtenIndex( line: string ): number | undefined {
  const [ token ] = ParseLine( line ) as [ Token, string ]
  if ( !token || token.command !== MatrixWrite ) return
  const index = ( token.args || [] ).find( arg => arg.code === GGG.Register )?.data?.[0]
  return isNumber( index ) ? index : undefined
}

function failed( result: RunResult ): boolean {
  return result.status !== "ok"
}

export class RemoteMatrices extends EventEmitter {
  runner: Runner
  machine: Machine
  map?: RemoteMatricesMap
  timeout?: number

  // From the latest list(): remote index -> spec and its raw G30 line.
  specs: Map<number, { spec: MatrixSpec, header: string }> = new Map()

  constructor( options: RemoteMatricesOptions ) {
    super()
    const { runner, machine, map, timeout } = options
    this.runner = runner
    this.machine = machine
    this.map = map
    this.timeout = timeout
  }

  // G1: the remote's buffers.
  async list(): Promise<MatrixSpec[]> {
    const [ result ] = await this.remote( MatrixList )
    this.specs.clear()
    const specs: MatrixSpec[] = []
    for ( const line of result.lines ) {
      const spec = parseSpec( line )
      if ( !spec ) continue
      this.specs.set( spec.index, { spec, header: line } )
      specs.push( spec )
    }
    return specs
  }

  // The local register a remote buffer mirrors into.
  localKey( key: MatrixKey ): MatrixKey {
    const fallback: MatrixSpec = isNumber( key )
      ? { index: key, name: "", dim: [], storage: "" }
      : { index: -1, name: String( key ), dim: [], storage: "" }
    const spec = this.cachedSpec( key ) || fallback
    const { map } = this
    let local: MatrixKey | undefined
    if ( isFunction( map ) ) {
      local = ( map as ( spec: MatrixSpec ) => MatrixKey | undefined )( spec )
    } else if ( map ) {
      const table = map as Record<string, MatrixKey>
      if ( spec.name && spec.name in table ) local = table[ spec.name ]
      else if ( spec.index >= 0 && String( spec.index ) in table ) local = table[ String( spec.index ) ]
    }
    if ( local === undefined || local === "" ) local = spec.name || spec.index
    return local
  }

  // The local Matrix for a remote key, if it has been mirrored.
  local( key: MatrixKey ): Matrix | undefined {
    return this.machine.getMatrix( this.localKey( key ) )
  }

  // G1 + G10: copy a remote buffer, shape and values, onto the local machine.
  async pull( key: MatrixKey ): Promise<Matrix> {
    await this.list()
    let entry = this.findSpec( key )
    if ( !entry ) throw new Error( `RemoteMatrices.pull: no remote buffer ${registerRef( key )}` )
    const [ result ] = await this.remote( `${MatrixRead} ${registerRef( key )}` )
    // Two buffers can share a name. The answer says which one R meant.
    const index = result.lines.map( line => writtenIndex( line ) ).find( i => i !== undefined )
    if ( index !== undefined ) entry = this.specs.get( index ) || entry
    const local = this.localKey( key )
    await this.replay( [ entry.header, ...result.lines ], local )
    return this.machine.getMatrix( local ) as Matrix
  }

  // Send a local buffer, shape and values, to the remote: the buffer's own
  // read code (G30 + G20), addressed to the remote key.
  async push( key: MatrixKey ): Promise<void> {
    const local = this.localKey( key )
    const matrix = this.machine.getMatrix( local )
    if ( !matrix ) throw new Error( `RemoteMatrices.push: no local buffer ${registerRef( local )}` )
    const ref = registerRef( key )
    const lines: string[] = []
    await this.list()
    const rank = this.cachedSpec( key )?.dim.length
    for ( const token of MatrixReadCode( matrix, { header: true, rank } ) ) {
      const line = rewriteLine( Format( token ), ref )
      if ( line ) lines.push( line )
    }
    await this.remote( lines.join( "\n" ) )
  }

  // One G25 on a remote buffer, replayed locally. The first poll of a buffer
  // brings all of it; later ones only what changed since.
  async poll( key: MatrixKey ): Promise<PollResult> {
    const [ result ] = await this.remote( `${MatrixWatch} ${registerRef( key )}` )
    const local = this.localKey( key )
    const header = result.lines.some( line => parseSpec( line ) )
    const lines = await this.replay( result.lines, local )
    const matrix = this.machine.getMatrix( local )
    const poll: PollResult = { key, local, lines, header, matrix }
    if ( lines.length ) this.emit( "change", poll )
    return poll
  }

  // Poll a remote buffer every `ms` until stopped; each change is replayed and
  // emitted as "change", each failure as "error". Polls never overlap. Returns
  // stop(). If the remote was already watching the buffer (its first answer
  // has no header), a pull() fills in what earlier polls took.
  watch( key: MatrixKey, ms: number = 100 ): () => void {
    let stopped = false
    let timer: ReturnType<typeof setTimeout> | undefined
    let first = true

    const tick = async () => {
      if ( stopped ) return
      try {
        const { header } = await this.poll( key )
        if ( first && !header && !stopped ) await this.pull( key )
        first = false
      } catch ( error ) {
        this.emit( "error", error )
      }
      if ( !stopped ) timer = setTimeout( tick, ms )
    }
    tick()

    return () => {
      stopped = true
      if ( timer ) clearTimeout( timer )
    }
  }

  private cachedSpec( key: MatrixKey ): MatrixSpec | undefined {
    return this.findSpec( key )?.spec
  }

  // A key resolves as R does: a number by index, a string by name, then a
  // numeric string by index.
  private findSpec( key: MatrixKey ) {
    if ( isNumber( key ) ) return this.specs.get( key )
    for ( const entry of this.specs.values() ) {
      if ( entry.spec.name === key ) return entry
    }
    const index = parseInt( String( key ) )
    return isNaN( index ) ? undefined : this.specs.get( index )
  }

  private async remote( cmd: string ): Promise<RunResult[]> {
    const results = await this.runner.run( cmd + "\n", { timeout: this.timeout } )
    const bad = results.find( failed )
    if ( bad ) throw new Error( `RemoteMatrices: ${bad.cmd.trim()} -> ${bad.status}` )
    return results
  }

  // Rewrite a remote answer to address `local` and run it on the local machine.
  private async replay( lines: string[], local: MatrixKey ): Promise<string[]> {
    const ref = registerRef( local )
    const rank = this.machine.getMatrix( local )?.dim.length
    const replay = lines.map( line => rewriteLine( line, ref, rank ) ).filter( Boolean ) as string[]
    if ( !replay.length ) return replay
    const out = await this.machine.run( replay.join( "\n" ) + "\n" )
    for ( const token of out ) {
      const text = Format( token )
      if ( text[0] !== GGG.Okay ) continue
      const args = text.split( GGG.Comment )[0].trim().split( /\s+/ )
      if ( args.some( a => a[0] === GGG.Failure ) )
        throw new Error( `RemoteMatrices: local replay failed: ${text.trim()}` )
    }
    return replay
  }
}

export default RemoteMatrices
