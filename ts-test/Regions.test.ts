import { RegionsAdd, RegionsClip, RegionsSubtract } from "../ts/ggggx/Regions"


describe("RegionsAdd", () => {
  test("will add from nothing", async () => {
    const regions = RegionsAdd( [0,4] )
    expect( regions ).toEqual( [ [0,4] ] )
  })

  test("will append at end", async () => {
    const regions = RegionsAdd( [5,8],  [ [0,4] ] )
    expect( regions ).toEqual( [ [0,4],[5,8] ] )
  })

  test("will append at start", async () => {
    const regions = RegionsAdd( [0,4],  [[5,8]] )
    expect( regions ).toEqual( [ [0,4],[5,8] ] )
  })

  test("will bridge", async () => {
    const regions = RegionsAdd( [3,6],  [[0,4],[5,8]] )
    expect( regions ).toEqual( [ [0,8] ] )
  })

  test("keeps every region after an insert", async () => {
    const regions = RegionsAdd( [2,3], [[0,1],[5,6],[10,11],[15,16]] )
    expect( regions ).toEqual( [ [0,1],[2,3],[5,6],[10,11],[15,16] ] )
  })

  test("keeps the merged start when the add ends before the next region", async () => {
    const regions = RegionsAdd( [2,5], [[0,4],[10,12]] )
    expect( regions ).toEqual( [ [0,5],[10,12] ] )
  })

  test("merges touching regions", async () => {
    expect( RegionsAdd( [4,8], [[0,4]] ) ).toEqual( [ [0,8] ] )
  })

  test("swallows regions inside the add", async () => {
    expect( RegionsAdd( [0,20], [[1,2],[5,6],[10,11]] ) ).toEqual( [ [0,20] ] )
  })
})

describe("RegionsClip", () => {
  test("keeps the parts inside the window", () => {
    expect( RegionsClip( [[0,3],[5,8],[10,12]], [2,6] ) ).toEqual( [ [2,3],[5,6] ] )
  })
})

describe("RegionsSubtract", () => {
  test("keeps the parts outside the window", () => {
    expect( RegionsSubtract( [[0,3],[5,8],[10,12]], [2,6] ) ).toEqual( [ [0,2],[6,8],[10,12] ] )
    expect( RegionsSubtract( [[0,10]], [2,6] ) ).toEqual( [ [0,2],[6,10] ] )
  })
})
