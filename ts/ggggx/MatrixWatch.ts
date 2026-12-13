import { GGGFail, HookArgs, Hooks } from "../ggg/Language"
import Matrix from "../ggg/Matrix"
import { DimSize } from "../ggg/Dim"
import { GXFails, MatrixEvents } from "./GXLanguage"
import { TargetHookCommand, TargetHookValue, TargetResolveNumbers } from "./Target"
import { MatrixReadCode } from "./MatrixRead"
import { Region, RegionsAdd, RegionsClip, RegionsSubtract } from "./Regions"

//
// G25 MatrixWatch: report what changed in a buffer since the last G25 on it.
//
// Poll-based by design. A response is a run of replayable lines -- a G30 header
// when the buffer is new to the watch or its shape changed, then one G20 per
// dirty region -- so a client mirrors a buffer by running each poll's output.
// (Unsolicited output would be dropped by a request/response driver such as
// Runner, which is why changes are not pushed as they happen.)
//
// The first G25 on a buffer reports all of it. After that only regions written
// since the previous G25 come back; an idle buffer answers with just OK. P/S
// limit a poll to a window: changes outside it are kept for a later poll.
//

type Watcher = {
  spec?: string        // index/name/dim/storage as last reported
  regions: Region[]    // dirty since the last report, sorted and disjoint
  listener: ( region: Region ) => void
}

function specOf( buffer: Matrix ): string {
  const { index, name, dim, storage } = buffer
  return JSON.stringify( [ index, name, dim, storage && storage.name ] )
}

function watcherFor( state: any, buffer: Matrix ): Watcher {
  const watchers: Map<Matrix, Watcher> = state.watchers = state.watchers || new Map()
  let watcher = watchers.get( buffer )
  if ( !watcher ) {
    const created: Watcher = {
      regions: [],
      listener: ( region: Region ) => {
        created.regions = RegionsAdd( [ region[0], region[1] ], created.regions )
      },
    }
    buffer.on( MatrixEvents.RegionChange, created.listener )
    watchers.set( buffer, created )
    watcher = created
  }
  return watcher
}

function MatrixWatchHookCommand( arg: HookArgs ) {
  TargetHookCommand( arg, {} )
  // E applies to this poll only.
  arg.state.encoding = undefined
}

function MatrixWatchHookValue( arg: HookArgs ) {
  TargetHookValue( arg )
}

function MatrixWatchHookEnd( arg: HookArgs ) {
  const { machine, state } = arg
  const { buffer } = TargetResolveNumbers( arg )

  if ( !buffer )
    return machine.outputFail( GGGFail.BufferNotFound, GXFails.BufferNotFound )

  const watcher = watcherFor( state, buffer )
  const total = DimSize( buffer.dim )

  // A new watch or a changed shape restates the header and the whole buffer.
  const spec = specOf( buffer )
  const header = watcher.spec !== spec
  if ( header ) {
    watcher.spec = spec
    watcher.regions = total > 0 ? [ [ 0, total ] ] : []
  }

  // Window, as G10: from P, to the end unless S gives a count.
  let start = state.offset?.[0] || 0
  if ( start < 0 || start > total ) start = 0
  let count = state.dim?.[0]
  if ( count === undefined || count === null || count > total - start ) count = total - start
  const window: Region = [ start, start + count ]

  const regions = RegionsClip( watcher.regions, window )
  watcher.regions = RegionsSubtract( watcher.regions, window )

  const encoding = state.encoding?.encoding || ( buffer.storage && buffer.storage.encoding )

  if ( header ) {
    for ( const line of MatrixReadCode( buffer, { header: true, data: false } ) )
      machine.output( { ...line, eol: true } )
  }

  if ( regions.length ) {
    for ( const line of MatrixReadCode( buffer, { header: false, encoding, regions } ) )
      machine.output( { ...line, eol: true } )
  }

  machine.outputOk()
}

export const MatrixWatchHooks = {
  [Hooks.Command]: MatrixWatchHookCommand,
  [Hooks.Value]: MatrixWatchHookValue,
  [Hooks.End]: MatrixWatchHookEnd,
}
