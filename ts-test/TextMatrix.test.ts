import { describe, expect, test } from "@jest/globals"
import KitchenSinkMachine from "../ts/KitchenSinkMachine"
import Matrix from "../ts/ggg/Matrix"
import Format from "../ts/ggg/Format"
import { Runner } from "../ts/stream/Runner"
import { utf8Length } from "../ts/common/util"
import { RemoteMatrices } from "../ts/ggggx/RemoteMatrices"
import { MatrixEvents } from "../ts/ggggx/GXLanguage"

// Text buffers beyond what cases/text.yaml covers: the host's side, memory,
// reset and long lines. Mirrored by test_matrix_text in cxx/test-pio/test_ggg.cpp.

function setup( limits:any = {} ) {
  const machine = new KitchenSinkMachine( { limits } )
  let out = ""
  machine.on( "output", ( token:any ) => { out += Format( token ) } )
  const run = async ( program:string ) => { out = ""; await machine.run( program ); return out }
  return { machine, run }
}

const refused = "OK F9; out of memory\n"
const long = ( length:number, char = "x" ) => char.repeat( length )

describe( "utf8Length", () => {
  test( "counts the bytes an encoder makes", () => {
    for ( const text of [ "", "a", "é", "☃", "💡", "a é ☃ 💡 z", "\u07ff\u0800\uffff" ] ) {
      expect( utf8Length( text ) ).toBe( new TextEncoder().encode( text ).length )
    }
  } )
} )

describe( "text Matrix", () => {
  test( "holds and returns text", () => {
    const names = new Matrix( { dim: [ 2, 2 ], storage: "Text", data: [ "a", "b", "é" ] } )
    expect( names.isText ).toBe( true )
    expect( [ 0, 1, 2, 3 ].map( i => names.readText( i ) ) ).toEqual( [ "a", "b", "é", "" ] )
    expect( names.readText( [ 0, 1 ] ) ).toBe( "é" )
    expect( names.readText( 4 ) ).toBeUndefined()
    expect( names.textBytes ).toBe( 4 )
    expect( names.writeText( "much longer", [ 1, 1 ] ) ).toBe( true )
    expect( names.writeText( "much longer", [ 1, 1 ] ) ).toBe( false )
    expect( names.writeText( "off the end", 4 ) ).toBe( false )
    expect( names.textBytes ).toBe( 15 )
  } )

  test( "is not read or written as numbers", () => {
    const names = new Matrix( { dim: [ 2 ], storage: "Text", data: [ "5" ] } )
    names.write( 7, 0 )
    names.clear( 7 )
    expect( names.readText( 0 ) ).toBe( "5" )
    expect( names.readNumber( 0, -1 ) ).toBe( -1 )
    expect( names.readIndex( 0, -1 ) ).toBe( -1 )
    const numbers = new Matrix( { dim: [ 2 ], data: [ 1, 2 ] } )
    expect( numbers.writeText( "a", 0 ) ).toBe( false )
    expect( numbers.readText( 0 ) ).toBeUndefined()
  } )

  test( "reports the cells that changed", () => {
    const names = new Matrix( { dim: [ 4 ], storage: "Text", data: [ "a", "b", "c", "d" ] } )
    const changed:any[] = []
    names.on( MatrixEvents.RegionChange, ( region:any ) => changed.push( region ) )
    names.writeText( [ "b", "B", "C", "d" ] as string[], 0 )
    names.writeText( [ "b", "B" ] as string[], 0 )
    expect( changed ).toEqual( [ [ 0, 3 ] ] )
  } )

  test( "keeps its longest length, and never cuts a text", () => {
    const codes = new Matrix( { dim: [ 2 ], storage: "Text(3)", data: [ "abc", "abcd" ] } )
    expect( codes.data ).toEqual( [ "abc", "" ] )
    codes.resize( { dim: [ 3 ] } )
    expect( codes.storage.name ).toBe( "Text(3)" )
    codes.resize( { storage: "Text(2)" } )
    expect( codes.data ).toEqual( [ "", "", "" ] )
    expect( codes.textBytes ).toBe( 0 )
  } )
} )

describe( "text buffer memory", () => {
  test( "text counts against maxMatrixMemory, and comes back", async () => {
    const { machine, run } = setup( { maxMatrixMemory: 2000 } )
    expect( await run( `G30 L"a" T"Text" S4` ) ).toBe( "OK\n" )
    const empty = machine.memory.used()
    expect( await run( `G20 R"a" V"${long( 1000 )}"` ) ).toBe( "OK\n" )
    expect( machine.memory.used() ).toBe( empty + 1000 )
    expect( await run( `G20 R"a" P1 V"${long( 1000 )}"` ) ).toBe( refused )
    expect( machine.getMatrix( "a" )!.readText( 1 ) ).toBe( "" )
    expect( await run( `G20 R"a" G1 V"${long( 300 )}"` ) ).toBe( "OK\n" )
    expect( machine.memory.used() ).toBe( empty + 1200 )
    expect( await run( `G20 R"a" G1 V""` ) ).toBe( "OK\n" )
    expect( machine.memory.used() ).toBe( empty )
  } )

  test( "G30 sees that V fits before it changes anything", async () => {
    const { machine, run } = setup( { maxMatrixMemory: 2000 } )
    await run( `G30 L"a" T"Text" S2 V"keep","me"` )
    const used = machine.memory.used()
    expect( await run( `G30 R"a" S8 G1 V"${long( 250 )}"` ) ).toBe( refused )
    expect( await run( `G30 R"a" G1 V"${long( 900 )}"` ) ).toBe( refused )
    expect( await run( `G30 L"b" T"Text" S8 G1 V"${long( 250 )}"` ) ).toBe( refused )
    expect( machine.getMatrix( "b" ) ).toBeUndefined()
    expect( machine.getMatrix( "a" )!.data ).toEqual( [ "keep", "me" ] )
    expect( machine.memory.used() ).toBe( used )
  } )

  test( "a reshape or a new longest length moves the count with the text", async () => {
    const { machine, run } = setup()
    await run( `G30 L"a" T"Text" S3 V"${long( 100 )}","${long( 50 )}","${long( 10 )}"` )
    const used = machine.memory.used()
    await run( `G30 R"a" T"Text(200)"` )
    expect( machine.memory.used() ).toBe( used )
    await run( `G30 R"a" S1` )
    expect( machine.memory.used() ).toBe( used - 60 - 2 * 24 )
  } )

  test( "text a program puts in a host's buffer counts until reset, which leaves it there", async () => {
    const { machine, run } = setup( { maxMatrixMemory: 500 } )
    const host = new Matrix( { dim: [ 2 ], storage: "Text(400)", data: [ "host" ] } )
    machine.getRegisterList( Matrix ).add( host, "host" )
    expect( await run( `G20 R"host" V"${long( 400 )}"` ) ).toBe( "OK\n" )
    expect( machine.memory.used() ).toBe( 396 )
    expect( await run( `G20 R"host" P1 V"${long( 400 )}"` ) ).toBe( refused )
    machine.reset()
    expect( machine.memory.used() ).toBe( 0 )
    expect( host.readText( 0 ) ).toBe( long( 400 ) )
    await run( `G20 R"host" V""` )
    expect( machine.memory.used() ).toBe( 0 )
  } )

  test( "reset gives a host's buffer its shape and longest length back", async () => {
    const { machine, run } = setup()
    const host = new Matrix( { dim: [ 2 ], storage: "Text(4)", data: [ "a", "b" ] } )
    machine.getRegisterList( Matrix ).add( host, "host" )
    expect( await run( `G30 R"host" S2,2 T"Text" L"mine" V"abcdef","B","c"` ) ).toBe( "OK\n" )
    machine.reset()
    expect( [ host.name, host.dim, host.storage.name ] ).toEqual( [ "host", [ 2 ], "Text(4)" ] )
    expect( host.data ).toEqual( [ "", "B" ] )       // the first is too long for it now
  } )

  test( "a locked text buffer takes text, and no other shape or length", async () => {
    const { machine, run } = setup()
    const host = new Matrix( { dim: [ 2 ], storage: "Text(4)" } )
    host.locked = true
    machine.getRegisterList( Matrix ).add( host, "host" )
    expect( await run( `G30 R"host" V"a","b"` ) ).toBe( "OK\n" )
    expect( await run( `G30 R"host" T"Text(8)"` ) ).toMatch( /F9; buffer is locked/ )
    expect( await run( `G30 R"host" S3` ) ).toMatch( /F9; buffer is locked/ )
    expect( host.data ).toEqual( [ "a", "b" ] )
  } )

  test( "text costs work by its length", async () => {
    const { run } = setup( { maxWork: 1000 } )
    await run( `G30 L"a" T"Text" V"${long( 2000 )}"` )
    expect( await run( `P13 A$a,$a,$a,$a,$a` ) ).toMatch( /F9; too much work/ )
  } )
} )

describe( "text buffer readback", () => {
  test( "a long buffer splits into lines that replay, each a coordinate", async () => {
    const { run } = setup()
    const texts = Array.from( { length: 12 }, ( _, i ) => long( 1500, String.fromCharCode( 97 + i ) ) )
    await run( `G30 L"a" T"Text" S4,3` )
    for ( let i = 0; i < 12; i++ ) await run( `G20 R"a" P${i % 4},${Math.floor( i / 4 )} V"${texts[i]}"` )
    const lines = ( await run( "G10 R\"a\"" ) ).split( "\n" )
    expect( lines.map( l => l.slice( 0, 11 ).split( " V" )[0] ) ).toEqual(
      [ "G20 R0 P0", "G20 R0 P2", "G20 R0 P0,1", "G20 R0 P2,1", "G20 R0 P0,2", "G20 R0 P2,2", "OK", "" ] )
    const copy = setup()
    await copy.run( "G30 L\"a\" T\"Text\" S4,3" )
    for ( const line of lines ) await copy.run( line )
    expect( copy.machine.getMatrix( "a" )!.data ).toEqual( texts )
  } )

  test( "a text longer than a line's share has a line to itself", async () => {
    const { run } = setup()
    await run( `G30 L"a" T"Text" V"a","${long( 9000 )}","b","c"` )
    const lines = ( await run( "G10 R\"a\"" ) ).trim().split( "\n" )
    expect( lines.map( l => l.length ) ).toEqual( [ 14, 9013, 18, 2 ] )
  } )

  test( "RemoteMatrices keeps text buffers in step", async () => {
    const remote = setup(), local = setup()
    await remote.run( `G30 L"names" T"Text(40)" S3 V"Lamp","say \\"hi\\"\\n","é;☃"` )
    const matrices = new RemoteMatrices( { runner: new Runner( { machine: remote.machine } ), machine: local.machine } )
    expect( ( await matrices.list() )[0].storage ).toBe( "Text(40)" )
    const names = await matrices.pull( "names" )
    expect( names.storage.name ).toBe( "Text(40)" )
    expect( names.data ).toEqual( [ "Lamp", "say \"hi\"\n", "é;☃" ] )
    names.writeText( "Fan", 0 )
    await matrices.push( "names" )
    expect( remote.machine.getMatrix( "names" )!.readText( 0 ) ).toBe( "Fan" )
  } )
} )
