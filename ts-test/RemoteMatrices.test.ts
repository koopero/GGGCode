import { describe, expect, test } from '@jest/globals'
import Machine from "../ts/ggg/Machine"
import Matrix from "../ts/ggg/Matrix"
import Format from "../ts/ggg/Format"
import { Runner } from "../ts/stream/Runner"
import { GXCommands } from "../ts/ggggx/GXCommands"
import { RemoteMatrices, PollResult, rewriteLine, registerRef } from "../ts/ggggx/RemoteMatrices"

// Two machines joined in-process: the Runner drives `remote`, and the
// RemoteMatrices mirror lands on `local`.
async function setup( program: string, map?: any ) {
  const remote = new Machine( { commands: GXCommands } )
  const local = new Machine( { commands: GXCommands } )
  await remote.run( program )
  const runner = new Runner( { machine: remote } )
  const matrices = new RemoteMatrices( { runner, machine: local, map } )
  return { remote, local, runner, matrices }
}

const data = ( m?: Matrix ) => m ? Array.from( m.data as number[] ) : undefined

const SOURCE = [
  'G30 L"a" S4',
  'G20 R"a" V1,2,3,4',
  'G30 L"img" S2,3 T"UNorm8"',
  'G20 R"img" V0,0.2,0.4,0.6,0.8,1',
  'G30 R2 S3',
  'G20 R2 V7,8,9',
].join( "\n" ) + "\n"

describe( "RemoteMatrices", () => {
  test( "list() reads the remote's buffers from G1", async () => {
    const { matrices } = await setup( SOURCE )
    expect( await matrices.list() ).toEqual( [
      { index: 0, name: "a", dim: [ 4 ], storage: "Array" },
      { index: 1, name: "img", dim: [ 2, 3 ], storage: "UNorm8" },
      { index: 2, name: "", dim: [ 3 ], storage: "Array" },
    ] )
  } )

  test( "pull() copies shape, storage and values", async () => {
    const { remote, matrices } = await setup( SOURCE )

    const a = await matrices.pull( "a" )
    expect( a.dim ).toEqual( [ 4 ] )
    expect( data( a ) ).toEqual( [ 1, 2, 3, 4 ] )

    const img = await matrices.pull( "img" )
    expect( img.dim ).toEqual( [ 2, 3 ] )
    expect( img.storage.name ).toEqual( "UNorm8" )
    expect( data( img ) ).toEqual( data( remote.getMatrix( "img" ) ) )

    // An unnamed buffer, addressed by index, keeps its index locally.
    const third = await matrices.pull( 2 )
    expect( data( third ) ).toEqual( [ 7, 8, 9 ] )
  } )

  test( "pull() of a missing buffer rejects", async () => {
    const { matrices } = await setup( SOURCE )
    await expect( matrices.pull( "nope" ) ).rejects.toThrow( /no remote buffer/ )
  } )

  test( "push() sends a local buffer to the remote", async () => {
    const { remote, local, matrices } = await setup( SOURCE )
    await local.run( 'G30 L"out" S2,2\nG20 R"out" V5,6,7,8\n' )

    await matrices.push( "out" )
    expect( remote.getMatrix( "out" )!.dim ).toEqual( [ 2, 2 ] )
    expect( data( remote.getMatrix( "out" ) ) ).toEqual( [ 5, 6, 7, 8 ] )

    // Pushing again overwrites in place.
    await local.run( 'G20 R"out" P1 V9\n' )
    await matrices.push( "out" )
    expect( data( remote.getMatrix( "out" ) ) ).toEqual( data( local.getMatrix( "out" ) ) )
  } )

  test( "push() of a bigger N-D buffer round-trips through G20 chunks", async () => {
    const { remote, local, matrices } = await setup( "" )
    await local.run( 'G30 L"big" S4,50\nG20 R"big" P0 V0:200\n' )
    await matrices.push( "big" )
    expect( data( remote.getMatrix( "big" ) ) ).toEqual( data( local.getMatrix( "big" ) ) )
  } )

  test( "poll() brings everything first, then only what changed", async () => {
    const { remote, matrices } = await setup( SOURCE )

    const first = await matrices.poll( "a" )
    expect( first.header ).toBe( true )
    expect( data( first.matrix ) ).toEqual( [ 1, 2, 3, 4 ] )

    const idle = await matrices.poll( "a" )
    expect( idle.lines ).toEqual( [] )

    await remote.run( 'G20 R"a" P1 V20\nG20 R"a" P3 V40\n' )
    const changed = await matrices.poll( "a" )
    expect( changed.header ).toBe( false )
    expect( changed.lines ).toEqual( [ 'G20 R"a" P1 V20', 'G20 R"a" P3 V40' ] )
    expect( data( changed.matrix ) ).toEqual( [ 1, 20, 3, 40 ] )
  } )

  test( "poll() follows a reshape on the remote", async () => {
    const { remote, matrices } = await setup( SOURCE )
    await matrices.poll( "img" )
    await remote.run( 'G30 R"img" S3,3\nG20 R"img" P0,2 V1,1,1\n' )
    const { header, matrix } = await matrices.poll( "img" )
    expect( header ).toBe( true )
    expect( matrix!.dim ).toEqual( [ 3, 3 ] )
    expect( data( matrix ) ).toEqual( data( remote.getMatrix( "img" ) ) )
  } )

  test( "a copy follows an axis that shrank to 1", async () => {
    const { remote, local, matrices } = await setup( 'G30 L"w" S3,3 V1:9\n' )
    const same = () => {
      expect( local.getMatrix( "w" )!.dim ).toEqual( remote.getMatrix( "w" )!.dim )
      expect( data( local.getMatrix( "w" ) ) ).toEqual( data( remote.getMatrix( "w" ) ) )
    }
    await matrices.poll( "w" )
    await remote.run( 'G30 R"w" S3,1\n' )
    await matrices.poll( "w" )
    same()
    await remote.run( 'G30 R"w" S3,3\n' )
    await matrices.pull( "w" )
    await remote.run( 'G30 R"w" S2,1\n' )
    await matrices.pull( "w" )
    same()
    await remote.run( 'G30 R"w" S2,4\n' )
    await matrices.push( "w" )
    same()
  } )

  test( "every storage is copied exactly", async () => {
    for ( const [ storage, scale, lo, hi ] of [ [ "UNorm8", 255, 0, 255 ], [ "Uint8", 1, 0, 255 ], [ "Norm8", 127, -128, 127 ],
      [ "Int8", 1, -128, 127 ], [ "UNorm4", 16, 0, 255 ], [ "Norm4", 8, -128, 127 ], [ "Norm16", 32767, -128, 127 ] ] as const ) {
      const { remote, matrices } = await setup( `G30 L"w" S256 T"${storage}"\n` )
      const w = remote.getMatrix( "w" )!
      for ( let k = lo; k <= hi; k++ ) w.data[ k - lo ] = k
      expect( data( await matrices.pull( "w" ) ) ).toEqual( data( w ) )
      // And from 6 digits, which is what C++ prints.
      const text = Array.from( w.data as number[] ).map( k => Number( ( k / scale ).toPrecision( 6 ) ) ).join()
      await remote.run( `G30 L"x" S256 T"${storage}" V${text}\n` )
      expect( data( remote.getMatrix( "x" ) ) ).toEqual( data( w ) )
    }
  } )

  test( "pull() of a name two buffers share copies the one R means", async () => {
    const { remote, matrices } = await setup( 'G30 L"w" S3 V1,2,3\nG30 L"x" S2,2 V5:8\nG30 R"x" L"w"\nG30 R9 L"w"\n' )
    const copy = await matrices.pull( "w" )
    expect( copy.dim ).toEqual( remote.getMatrix( "w" )!.dim )
    expect( data( copy ) ).toEqual( data( remote.getMatrix( "w" ) ) )
  } )

  test( "watch() keeps a mirror in step until stopped", async () => {
    const { remote, local, matrices } = await setup( SOURCE )
    const changes: PollResult[] = []
    matrices.on( "change", ( poll: PollResult ) => changes.push( poll ) )

    const waitFor = async ( check: () => boolean ) => {
      for ( let i = 0; i < 100 && !check(); i++ ) await new Promise( r => setTimeout( r, 5 ) )
      expect( check() ).toBe( true )
    }

    const stop = matrices.watch( "a", 5 )
    await waitFor( () => changes.length === 1 )
    expect( data( local.getMatrix( "a" ) ) ).toEqual( [ 1, 2, 3, 4 ] )

    await remote.run( 'G20 R"a" P2 V30\n' )
    await waitFor( () => changes.length === 2 )
    expect( changes[1].lines ).toEqual( [ 'G20 R"a" P2 V30' ] )
    expect( data( local.getMatrix( "a" ) ) ).toEqual( [ 1, 2, 30, 4 ] )

    stop()
    await new Promise( r => setTimeout( r, 20 ) )
    await remote.run( 'G20 R"a" P0 V100\n' )
    await new Promise( r => setTimeout( r, 30 ) )
    expect( data( local.getMatrix( "a" ) ) ).toEqual( [ 1, 2, 30, 4 ] )
    expect( changes ).toHaveLength( 2 )
  } )

  test( "watch() pulls first when the remote was already watching", async () => {
    const { remote, local, matrices } = await setup( SOURCE )
    await remote.run( 'G25 R"a"\n' )      // someone else took the full report
    await remote.run( 'G20 R"a" P0 V9\n' )

    const stop = matrices.watch( "a", 5 )
    for ( let i = 0; i < 100 && data( local.getMatrix( "a" ) )?.[3] !== 4; i++ )
      await new Promise( r => setTimeout( r, 5 ) )
    stop()
    expect( data( local.getMatrix( "a" ) ) ).toEqual( [ 9, 2, 3, 4 ] )
  } )

  test( "map renames registers so two remotes don't clash", async () => {
    const left = await setup( 'G30 L"frame" S3\nG20 R"frame" V1,2,3\n' )
    const right = await setup( 'G30 L"frame" S3\nG20 R"frame" V4,5,6\n' )

    const local = new Machine( { commands: GXCommands } )
    const a = new RemoteMatrices( { runner: left.runner, machine: local, map: { frame: "leftFrame" } } )
    const b = new RemoteMatrices( { runner: right.runner, machine: local, map: ( spec ) => `right.${spec.name}` } )

    await a.pull( "frame" )
    await b.pull( "frame" )
    expect( data( local.getMatrix( "leftFrame" ) ) ).toEqual( [ 1, 2, 3 ] )
    expect( data( local.getMatrix( "right.frame" ) ) ).toEqual( [ 4, 5, 6 ] )
    expect( local.getMatrix( "frame" ) ).toBeUndefined()

    // Watching through a map lands changes in the mapped register too.
    await b.poll( "frame" )
    await right.remote.run( 'G20 R"frame" P1 V50\n' )
    const { local: key, lines } = await b.poll( "frame" )
    expect( key ).toEqual( "right.frame" )
    expect( lines ).toEqual( [ 'G20 R"right.frame" P1 V50' ] )
    expect( data( local.getMatrix( "right.frame" ) ) ).toEqual( [ 4, 50, 6 ] )
    expect( data( local.getMatrix( "leftFrame" ) ) ).toEqual( [ 1, 2, 3 ] )

    // And push sends a mapped local buffer back under its remote name.
    await local.run( 'G20 R"leftFrame" V7,7,7\n' )
    await a.push( "frame" )
    expect( data( left.remote.getMatrix( "frame" ) ) ).toEqual( [ 7, 7, 7 ] )
  } )

  test( "map by remote index", async () => {
    const { local, matrices } = await setup( SOURCE, { "2": "third" } )
    await matrices.pull( 2 )
    expect( data( local.getMatrix( "third" ) ) ).toEqual( [ 7, 8, 9 ] )
  } )

  test( "a name given by an earlier local G30 doesn't stick to the mirror", async () => {
    const { local, matrices } = await setup( SOURCE )
    await local.run( 'G30 L"mine" S2\n' )
    await matrices.pull( "a" )
    expect( data( local.getMatrix( "a" ) ) ).toEqual( [ 1, 2, 3, 4 ] )
    expect( local.getMatrix( "mine" )!.dim ).toEqual( [ 2 ] )
  } )

  test( "works over a text transport, as on a serial port or socket", async () => {
    const remote = new Machine( { commands: GXCommands } )
    await remote.run( SOURCE )
    const wire: string[] = []
    const runner = new Runner( { write: ( text ) => { wire.push( text ); remote.run( text ) } } )
    remote.on( "output", ( token: any ) => runner.feed( Format( token ) ) )

    const local = new Machine( { commands: GXCommands } )
    const matrices = new RemoteMatrices( { runner, machine: local } )

    const img = await matrices.pull( "img" )
    expect( data( img ) ).toEqual( data( remote.getMatrix( "img" ) ) )

    await matrices.poll( "a" )
    await remote.run( 'G20 R"a" P2 V33\n' )
    const { lines } = await matrices.poll( "a" )
    expect( lines ).toEqual( [ 'G20 R"a" P2 V33' ] )
    expect( wire.every( text => typeof text === "string" ) ).toBe( true )
  } )

  test( "a failing remote command rejects", async () => {
    const { matrices } = await setup( SOURCE )
    await expect( matrices.poll( "nope" ) ).rejects.toThrow( /G25 R"nope" -> fail/ )
  } )
} )

describe( "rewriteLine", () => {
  test( "replaces R, drops L, keeps the rest byte for byte", () => {
    expect( rewriteLine( 'G30 R1 L"img" S2,3 T"UNorm8"', registerRef( "x" ) ) ).toEqual( 'G30 R"x" S2,3 T"UNorm8"' )
    expect( rewriteLine( "G20 R1 P0,1 V0H00ff", registerRef( 4 ) ) ).toEqual( "G20 R4 P0,1 V0H00ff" )
  } )

  test( "replays nothing but G30 and G20", () => {
    expect( rewriteLine( "G-1; List buffers", "R0" ) ).toBeNull()
    expect( rewriteLine( 'T10 L"evil"', "R0" ) ).toBeNull()
    expect( rewriteLine( "OK", "R0" ) ).toBeNull()
  } )

  test( "escapes quotes in names", () => {
    expect( registerRef( 'a"b' ) ).toEqual( 'R"a\\"b"' )
  } )
} )
