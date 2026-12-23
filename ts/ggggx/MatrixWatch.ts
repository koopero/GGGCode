import { GGGFail, HookArgs, Hooks } from "../ggg/Language"
import Matrix from "../ggg/Matrix"
import { DimSize } from "../ggg/Dim"
import { GXFails, MatrixEvents } from "./GXLanguage"
import { TargetHookCode, TargetHookCommand, TargetHookValue, TargetResolveNumbers } from "./Target"
import { boxFits, lineValues, MatrixReadCode } from "./MatrixRead"
import { MachineEvents } from "../ggg/Machine"
import { MemoryPerObject, MemoryPool } from "../ggg/Memory"
import { MaxRegions, Region, RegionsAdd, BoxRegions, RegionsClipAll, RegionsSubtractAll } from "./Regions"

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
  rank: number         // axes last reported: a reshape to fewer has to say the rest are 1
  regions: Region[]    // dirty since the last report, sorted and disjoint
  listener: ( region: Region ) => void
}

function specOf( buffer: Matrix ): string {
  const { index, name, dim, storage } = buffer
  return JSON.stringify( [ index, name, dim, storage && storage.name ] )
}

// Undefined when there is no memory for a new one.
function watcherFor( machine: any, state: any, buffer: Matrix ): Watcher | undefined {
  const watchers: Map<Matrix, Watcher> = state.watchers = state.watchers || new Map()
  let watcher = watchers.get( buffer )
  if ( !watcher ) {
    const created: Watcher = {
      rank: 0,
      regions: [],
      listener: ( region: Region ) => {
        // Each write goes through the whole list.
        machine.meter.spend( created.regions.length >> 5 )
        created.regions = RegionsAdd( [ region[0], region[1] ], created.regions )
      },
    }
    const bytes = Math.min( Math.floor( DimSize( buffer.dim ) / 2 ) + 1, MaxRegions ) * 16 + MemoryPerObject
    if ( !machine.memory.charge( created, MemoryPool.Matrix, bytes ) ) return
    buffer.on( MatrixEvents.RegionChange, created.listener )
    // The buffer may be the host's, and outlive the program watching it.
    const stop = () => {
      buffer.off( MatrixEvents.RegionChange, created.listener )
      machine.off( MachineEvents.Reset, stop )
    }
    machine.on( MachineEvents.Reset, stop )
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

  const watcher = watcherFor( machine, state, buffer )
  if ( !watcher ) return machine.outputFail( GGGFail.LimitExceeded, "out of memory" )
  const total = DimSize( buffer.dim )

  // A new watch or a changed shape restates the header and the whole buffer.
  const spec = specOf( buffer )
  const header = watcher.spec !== spec
  if ( header ) {
    watcher.spec = spec
    watcher.regions = total > 0 ? [ [ 0, total ] ] : []
  }

  // Window, as G10: the box P/S give (by default the whole buffer).
  if ( !boxFits( machine, buffer, state.offset, state.dim ) ) return
  const windows = BoxRegions( buffer.dim, state.offset, state.dim )
  if ( !machine.work( Math.ceil( windows.length * ( watcher.regions.length + 16 ) / 16 ) ) ) return
  const regions = RegionsClipAll( watcher.regions, windows )
  watcher.regions = RegionsSubtractAll( watcher.regions, windows )

  const encoding = state.encoding?.encoding || ( buffer.storage && buffer.storage.encoding )

  if ( header ) {
    for ( const line of MatrixReadCode( buffer, { header: true, data: false, rank: watcher.rank } ) )
      machine.output( { ...line, eol: true } )
    watcher.rank = buffer.dim.length
  }

  if ( regions.length ) {
    for ( const line of MatrixReadCode( buffer, { header: false, encoding, regions } ) ) {
      if ( !machine.work( lineValues( line ) ) ) return
      machine.output( { ...line, eol: true } )
    }
  }

  machine.outputOk()
}

export const MatrixWatchHooks = {
  [Hooks.Command]: MatrixWatchHookCommand,
  [Hooks.Code]: TargetHookCode,
  [Hooks.Value]: MatrixWatchHookValue,
  [Hooks.End]: MatrixWatchHookEnd,
}
