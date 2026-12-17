import { describe, expect, test, jest } from '@jest/globals'
import Matrix from "../ts/ggg/Matrix"
import { GGG } from "../ts/ggg/Language"
import { GXCommandNames, MatrixEvents } from "../ts/ggggx/GXLanguage"
import Machine from "../ts/ggg/Machine"
import Format from "../ts/ggg/Format"
import { GXCommands } from "../ts/ggggx/GXCommands"


function ggggxMachine() {
  const machine = new Machine( { commands: GXCommands } )
  return machine 
}


describe("Matrix", () => {
  test("will initialize", () => {
    const buffer = new Matrix()
    expect( buffer ).toBeDefined()
    expect( buffer ).toBeInstanceOf( Matrix )
    const { dim, data } = buffer
    expect( dim ).toEqual( [] )
    expect( data ).toEqual( [] )
  })

  describe("resize", () => {
    test("simple", () => {
      const buffer = new Matrix()
      buffer.resize( [4,3,2,1] )
      const { dim, data } = buffer
      expect( dim ).toEqual( [4,3,2] )
      expect( data.length ).toEqual( 24 )
    })

    test("preserve data", () => {
      const buffer = new Matrix( { 
        dim: [2],
        data: [0,1],
      })

      expect( buffer.data ).toEqual( [0,1] )
      buffer.resize( [2,2] )
      expect( buffer.data ).toEqual( [0,1,0,0] )
    })

    // test("emits event", () => {

    //   const buffer = new Matrix( { dim: [1,1,2] } )
    //   const onResize = jest.fn()
    //   buffer.on( MatrixEvents.Resize, onResize )
    //   buffer.resize( [1,2,2] )
    //   buffer.resize( [1,2,2] )
    //   expect( onResize ).toHaveBeenCalledTimes( 1 )
    // })
  })

  test("write", () => {
    const buffer = new Matrix()
    buffer.resize( [4,3,2,1] )
    buffer.write( [1,2,3,4] )
    expect( buffer.data[3] ).toEqual( 4 )
  })

  test("read", () => {
    const buffer = new Matrix()
    buffer.resize( 4 )
    buffer.write( [1,2,3,4] )
    expect( buffer.read( 2, 0 ) ).toEqual( 3 )
    expect( buffer.read( 2, [0,0] ) ).toEqual( [3,4] )
    expect( buffer.read( 2, { r:0,g:0} ) ).toEqual( {r:3,g:4} )
  })


  describe("UNorm8", () => {
    test("initialize", () => {
      const buffer = new Matrix( "UNorm8" )
      buffer.resize( [4,3,2,1] )
      expect( buffer.data ).toEqual( new Uint8Array(24) )
    })
    test("write", () => {
      const buffer = new Matrix( "UNorm8" )
      buffer.resize( [3] )
      buffer.write( [1] )
      expect( buffer.data ).toEqual( Uint8Array.from( [255,0,0] ) )
      expect( buffer.read() ).toEqual( 1 )
    })
  })

  describe("events", () => {
    describe(MatrixEvents.RegionChange, () => {
      test("will emit", () => {
        const buffer = new Matrix( {
          dim: [2,2]
        })

        const onRegion = jest.fn()

        buffer.on( MatrixEvents.RegionChange, onRegion )

        buffer.write( [1,1], [0,1] )

        expect( onRegion ).toHaveBeenCalledTimes( 1 )
        expect( onRegion ).toHaveBeenCalledWith( [2,4] )
      })
    })
  })
})




const TestBufferIndexToken = `${GGG.Register}1`


const RunTestBuffer = `
  ${GXCommandNames.MatrixInit} ${TestBufferIndexToken} D2,2,2,2 N"Test" 
  ${GXCommandNames.MatrixWrite} ${TestBufferIndexToken} V0.25,0.5
`


// describe(`command: ${GXCommandNames.MatrixRead}`, () => {
//   test("will dump", async () => {
//     const machine = ggggxMachine()
//     await machine.run( `
//       ${RunTestBuffer}
//     `)

//     const result = await machine.run( `
//       ${GXCommandNames.MatrixRead} ${TestBufferIndexToken}
//     `)

//     const secondMachine = ggggxMachine()
//     await secondMachine.run( result )

//   })
// })

describe(GXCommandNames.MatrixWatch, () => {
  // test("will watch", async () => { 
  //   const machine = ggggxMachine()
  //   await machine.run( `
  //     ${RunTestBuffer}
  //   `)

  //   let result = await machine.run( `
  //     ${ggggxCodes.WatchBuffers} ${TestBufferIndexToken}
  //   `)

  //   // engine.buffers.get(1).write( [0.25,1] )


  //   result = await machine.run( `
  //     ${ggggxCodes.WatchBuffers} E8 ${TestBufferIndexToken}
  //   `)

  //   expect( Format( result ) ).toEqual( `G1 ${TestBufferIndexToken} O1 V0Hff\nOK\n` )

  // })
})

describe(GXCommandNames.MatrixList, () => {
  test("lists buffers created by Init", async () => {
    const machine = ggggxMachine()
    const out = await machine.run( 'G30 R0 S4\nG30 L"buf" S2,2\nG1\n' )
    const text = out.map( t => Format( t ) ).join( "" )
    expect( text ).toContain( "G-1" )                     // list-response header
    expect( text ).toContain( 'G30 R0 S4 T"Array"' )      // unnamed: no L
    expect( text ).toContain( 'G30 R1 L"buf" S2,2 T"Array"' )
  })

  test("replays as G30 lines that recreate the buffers", async () => {
    const machine = ggggxMachine()
    const out = await machine.run( 'G30 L"a" S3 T"UNorm8"\nG30 L"b" S2,2\nG1\n' )
    const lines = out.map( t => Format( t ) ).filter( l => l.startsWith( "G30" ) ).join( "\n" )

    const mirror = ggggxMachine()
    await mirror.run( lines + "\n" )
    expect( mirror.getMatrix( "a" )!.dim ).toEqual( [ 3 ] )
    expect( mirror.getMatrix( "a" )!.storage.name ).toEqual( "UNorm8" )
    expect( mirror.getMatrix( "b" )!.dim ).toEqual( [ 2, 2 ] )
  })

  test("emits only the header when there are no buffers", async () => {
    const machine = ggggxMachine()
    const out = await machine.run( "G1\n" )
    const text = out.map( t => Format( t ) ).join( "" )
    expect( text ).toContain( "G-1" )
    expect( text ).not.toContain( "G30" )         // no buffer lines
  })
})


describe(`${GXCommandNames.MatrixRead} encoding (E)`, () => {
  const read = async ( e:string ) => {
    const machine = ggggxMachine()
    const out = await machine.run( `G30 L"b" S4\nG20 R"b" V1,15,200,0.5\nG10 R"b" ${e}\n` )
    return out.map( t => Format( t ) ).join( "" ).split( "\n" ).find( l => l.startsWith( "G20" ) )
  }

  test.each( [
    [ 'E"V"',  "G20 R0 P0 V1,15,200,0.5" ],
    [ 'E"0H"', "G20 R0 P0 V0Hffffff7f" ],
    [ 'E8',    "G20 R0 P0 V0Hffffff7f" ],
    [ 'E"0G"', "G20 R0 P0 V0G010fc800" ],   // raw bytes; 0.5 floors to 00
    [ 'E23',   "G20 R0 P0 V0G010fc800" ],
    [ 'E"0I"', "G20 R0 P0 V0I1ff0" ],       // raw nibbles; 200 clamps to f
    [ 'E24',   "G20 R0 P0 V0I1ff0" ],
  ] )( "G10 %s", async ( e, expected ) => {
    expect( await read( e ) ).toEqual( expected )
  } )
})

describe(GXCommandNames.MatrixInit + " on a locked matrix", () => {
  async function lockedMachine() {
    const machine = ggggxMachine()
    await machine.run( 'G30 L"strip" S3,8\n' )
    const strip = machine.getMatrix( "strip" )!
    strip.locked = true
    return { machine, strip }
  }

  const text = ( out ) => out.map( t => Format( t ) ).join( "\n" )

  test("refuses a new size", async () => {
    const { machine, strip } = await lockedMachine()
    const out = await machine.run( 'G30 R"strip" S3,16\n' )
    expect( text( out ) ).toContain( "F9; buffer is locked" )
    expect( strip.dim ).toEqual( [ 3, 8 ] )
  })

  test("refuses a new storage", async () => {
    const { machine, strip } = await lockedMachine()
    const out = await machine.run( 'G30 R"strip" T"UNorm8"\n' )
    expect( text( out ) ).toContain( "F9; buffer is locked" )
    expect( strip.storage.name ).toEqual( "Array" )
  })

  test("accepts its own shape, and a rename", async () => {
    const { machine, strip } = await lockedMachine()
    const out = await machine.run( 'G30 R"strip" S3,8 L"leds"\n' )
    expect( text( out ).trim() ).toEqual( "OK" )
    expect( machine.getMatrix( "leds" ) ).toBe( strip )
  })

  test("resize() refuses too", () => {
    const m = new Matrix( { dim: [ 2 ] } )
    m.locked = true
    expect( m.resize( [ 4 ] ) ).toBe( false )
    expect( m.dim ).toEqual( [ 2 ] )
  })
})
