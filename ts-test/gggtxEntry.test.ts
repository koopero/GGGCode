import { describe, expect, jest, test } from '@jest/globals'

// gggcode/gggtx is the machine, flow and buffers alone: a host that only runs
// programs (in a browser too) loads no image, PNG or socket code with it.
describe( "gggcode/gggtx", () => {
  test( "loads no PNG or socket code", () => {
    jest.isolateModules( () => {
      for ( const heavy of [ "fast-png", "ws" ] ) {
        jest.doMock( heavy, () => { throw new Error( `gggtx loaded ${heavy}` ) } )
      }
      const entry = require( "../ts/gggtx" )
      expect( Object.keys( entry ) ).toEqual( expect.arrayContaining( [ "Machine", "Matrix", "gggtxFlowCommands", "GXCommands" ] ) )
    } )
  } )

  test( "runs flow over a buffer the host made", async () => {
    const { Machine, Matrix, Hooks, gggtxFlowCommands, GXCommands } = require( "../ts/gggtx" )
    const seen: number[] = []
    const machine = new Machine( {
      commands: { ...gggtxFlowCommands, ...GXCommands, B2: { [Hooks.Value]: ( { value }: any ) => seen.push( value ) } },
    } )
    const pads = new Matrix( { dim: [ 4, 2 ] } )
    machine.getRegisterList( Matrix ).add( pads, { name: "pads" } )
    pads.write( [ 9 ], 5 )
    await machine.run( 'T9 V1:2\nB2 V$pads[1|1]\nT0' )
    expect( seen ).toEqual( [ 9, 9 ] )
  } )
} )
