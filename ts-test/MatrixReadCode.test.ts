import Matrix from "../ts/ggg/Matrix"
import { GGG } from "../ts/ggg/Language"
import { GXCommandNames as GX } from "../ts/ggggx/GXLanguage"
import { MatrixReadCode, ReplayCoord, ReplayPieces } from "../ts/ggggx/MatrixRead"
import Machine from "../ts/ggg/Machine"
import { GXCommands } from "../ts/ggggx/GXCommands"
import Format from "../ts/ggg/Format"

describe("MatrixReadCode", () => {
  test("saveCode", () => {
    const name = "Test"
    const index = 2
    const dim = [ 2, 3 ]
    const data = [1,2,3,4,5,6] 
    const chunk = 3
    const buffer = new Matrix( { dim, name, index } )
    buffer.write( data )

    const gen = MatrixReadCode( buffer, { chunk }  )
    const lines = Array.from( gen )
    const codes = lines.map( ( line ) => Format( line ) )
    const register = `${GGG.Register}${index}`
    expect( codes ).toEqual( [
      `${GX.MatrixInit} ${register} ${GGG.Alias}"${name}" ${GGG.Size}${dim} ${GGG.Storage}"Array"`,
      // G20's P is a component-first coordinate that fills to the end of each
      // axis, so a chunk starting mid-row splits where it would wrap the row.
      `${GX.MatrixWrite} ${register} ${GGG.Offset}0 ${GGG.Value}1,2,3`,
      `${GX.MatrixWrite} ${register} ${GGG.Offset}1,1 ${GGG.Value}4`,
      `${GX.MatrixWrite} ${register} ${GGG.Offset}0,2 ${GGG.Value}5,6`,
    ] )
  })
})

describe("ReplayPieces / ReplayCoord", () => {
  test("a 1-D run is one piece at a flat offset", () => {
    expect( [ ...ReplayPieces( [ 10 ], 3, 8 ) ] ).toEqual( [ [ 3, 8 ] ] )
    expect( ReplayCoord( [ 10 ], 3 ) ).toEqual( [ 3 ] )
  })

  test("an N-D run splits at most once per axis", () => {
    // dim 4x5x6: from (1,2,0) finish the row, then the plane, then the rest.
    expect( [ ...ReplayPieces( [ 4, 5, 6 ], 9, 120 ) ] ).toEqual( [ [ 9, 12 ], [ 12, 20 ], [ 20, 120 ] ] )
    expect( ReplayCoord( [ 4, 5, 6 ], 9 ) ).toEqual( [ 1, 2 ] )
    expect( ReplayCoord( [ 4, 5, 6 ], 20 ) ).toEqual( [ 0, 0, 1 ] )
    expect( ReplayCoord( [ 4, 5, 6 ], 0 ) ).toEqual( [ 0 ] )
  })

  test("G20 replays every piece onto the same cells", async () => {
    for ( const dim of [ [ 200 ], [ 4, 40 ], [ 3, 5, 7 ] ] ) {
      const total = dim.reduce( ( a, b ) => a * b, 1 )
      const source = new Matrix( { dim, index: 0, name: "s" } )
      source.write( Array.from( { length: total }, ( _, i ) => i + 1 ) )
      for ( const [ start, end, chunk ] of [ [ 0, total, 128 ], [ 1, total - 1, 7 ], [ 5, 6, 3 ] ] ) {
        const lines = [ ...MatrixReadCode( source, { region: [ start, end ], chunk } ) ]
          .map( t => Format( t ) ).join( "\n" )
        const mirror = new Machine( { commands: GXCommands } )
        await mirror.run( lines + "\n" )
        const want = Array.from( source.data as number[] ).map( ( v, i ) => i >= start && i < end ? v : 0 )
        expect( Array.from( mirror.getMatrix( 0 )!.data as number[] ) ).toEqual( want )
      }
    }
  })
})
