import { describe, test, expect } from "@jest/globals"
import Matrix from "../ts/ggg/Matrix"
import { Blit, buildTransform, applyTransform } from "../ts/ggggx/Blit"

function mk( dim: number[], data?: number[] ) {
  return new Matrix( { dim, data: data ?? new Array( dim.reduce( ( a, b ) => a * b, 1 ) ).fill( 0 ) } )
}

describe( "Blit", () => {
  // source 3x3 = 1..9
  const srcData = [ 1, 2, 3, 4, 5, 6, 7, 8, 9 ]

  test( "an unknown mode falls back to an identity copy (no separate identity mode)", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "identity" } )   // "identity" is no longer a mode
    expect( d.data ).toEqual( srcData )
  } )

  test( "affine identity copies the source", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "affine", matrix: [ 1, 0, 0, 0, 1, 0 ] } )
    expect( d.data ).toEqual( srcData )
  } )

  test( "default (no mode) is a box of the full source -- identity copy", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), {} )
    expect( d.data ).toEqual( srcData )
  } )

  test( "explicit full-source box [0,dim] copies the source", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "box", matrix: [ 0, 3, 0, 3 ] } )
    expect( d.data ).toEqual( srcData )
  } )

  test( "mode by index (0 = box) with a default box copies the source", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: 0 } )
    expect( d.data ).toEqual( srcData )
  } )

  test( "half-extent box [0,1.5] nearest magnifies the top-left", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "box", matrix: [ 0, 1.5, 0, 1.5 ], filter: [ "nearest" ] } )
    expect( d.data ).toEqual( [ 1, 1, 2, 1, 1, 2, 4, 4, 5 ] )
  } )

  test( "box sub-region [1,3] selects + stretches source columns 1..3 (nearest)", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "box", matrix: [ 1, 3, 0, 3 ], filter: [ "nearest" ] } )
    expect( d.data ).toEqual( [ 2, 2, 3, 5, 5, 6, 8, 8, 9 ] )
  } )

  test( "map points each dest axis at a source axis (srcAxis,min,max) -- generalizes box", () => {
    // dest0<-src0 full, dest1<-src1 [1,3]  ==  box [0,3,1,3]
    const a = mk( [ 3, 3 ] )
    Blit( a, mk( [ 3, 3 ], srcData ), { mode: "map", matrix: [ 0, 0, 3, 1, 1, 3 ], filter: [ "nearest" ] } )
    expect( a.data ).toEqual( [ 4, 5, 6, 4, 5, 6, 7, 8, 9 ] )
  } )

  test( "map swaps axes -> transpose, and swap+reverse -> a quarter-turn rotation", () => {
    const t = mk( [ 3, 3 ] )           // dest0<-src1, dest1<-src0 = transpose
    Blit( t, mk( [ 3, 3 ], srcData ), { mode: "map", matrix: [ 1, 0, 3, 0, 0, 3 ], filter: [ "nearest" ] } )
    expect( t.data ).toEqual( [ 1, 4, 7, 2, 5, 8, 3, 6, 9 ] )
    const r = mk( [ 3, 3 ] )           // dest0<-src1 reversed, dest1<-src0 = 90 deg CW
    Blit( r, mk( [ 3, 3 ], srcData ), { mode: "map", matrix: [ 1, 2.5, -0.5, 0, 0, 3 ], filter: [ "nearest" ] } )
    expect( r.data ).toEqual( [ 7, 4, 1, 8, 5, 2, 9, 6, 3 ] )
  } )

  test( "offset adds a source-pixel lookup displacement without scaling", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), {
      mode: "offset", matrix: [ 1, 0 ], filter: [ "nearest" ], edges: [ "zero" ]
    } )
    expect( d.data ).toEqual( [ 2, 3, 0, 5, 6, 0, 8, 9, 0 ] )
  } )

  test( "offset keeps one-to-one pixel scale when source and dest sizes differ", () => {
    const d = mk( [ 4 ] )
    Blit( d, mk( [ 2 ], [ 10, 20 ] ), {
      mode: "offset", filter: [ "nearest" ], edges: [ "zero" ]
    } )
    expect( d.data ).toEqual( [ 10, 20, 0, 0 ] )
  } )

  test( "fractional offset composes with linear filtering", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), {
      mode: "offset", matrix: [ 0.5, 0 ], edges: [ "hold" ]
    } )
    expect( d.data ).toEqual( [ 1.5, 2.5, 3, 4.5, 5.5, 6, 7.5, 8.5, 9 ] )
  } )

  test( "offset uses absolute destination coordinates inside a P/S region", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), {
      mode: "offset", matrix: [ -1, -1 ], offset: [ 1, 1 ], size: [ 1, 1 ],
      filter: [ "nearest" ], edges: [ "zero" ]
    } )
    expect( d.data ).toEqual( [ 0, 0, 0, 0, 1, 0, 0, 0, 0 ] )
  } )

  test( "axis-0 shifted box (nearest, hold) shifts along the innermost axis", () => {
    const d = mk( [ 3, 3 ] )
    // box [1.2,4.2] on axis 0 == old scale 1 + translate 0.4 (1.2/3); held at edge.
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "box", matrix: [ 1.2, 4.2, 0, 3 ], filter: [ "nearest" ], edges: [ "hold" ] } )
    expect( d.data ).toEqual( [ 2, 3, 3, 5, 6, 6, 8, 9, 9 ] )
  } )

  test( "per-axis filter: linear on X, nearest on Y (I0,1) -- smooth columns, stepped rows", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "box", matrix: [ 0, 1.5, 0, 1.5 ], filter: [ "linear", "nearest" ] } )
    expect( d.data ).toEqual( [ 1, 1.5, 2, 1, 1.5, 2, 4, 4.5, 5 ] )
  } )

  test( "lerp with minify: linear filter + no fold ignores the footprint, just lerps the centre (aliases)", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "box", matrix: [ 0, 4.5, 0, 4.5 ], edges: [ "hold" ] } )
    expect( d.data ).toEqual( [ 1, 2.5, 3, 5.5, 7, 7.5, 7, 8.5, 9 ] )
  } )

  test( "minify: explicit mean fold box-averages the footprint (anti-aliases)", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "box", matrix: [ 0, 6, 0, 6 ], filter: [ "mean" ], edges: [ "hold" ] } )
    expect( d.data ).toEqual( [ 1, 2.5, 3, 5.5, 7, 7.5, 7, 8.5, 9 ] )
  } )

  test( "minify: separable per-axis fold F4,2 -- max-pool X, mean-pool Y", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "box", matrix: [ 0, 6, 0, 6 ], filter: [ "max", "mean" ], edges: [ "hold" ] } )
    expect( d.data ).toEqual( [ 1, 3, 3, 5.5, 7.5, 7.5, 7, 9, 9 ] )
  } )

  test( "buildTransform / applyTransform: box maps dest cells to the pixel rect", () => {
    const H = buildTransform( "box", [ 2, 7, 3, 8 ], 2, [ 10, 10 ] )
    expect( applyTransform( H, [ 0, 0 ], [ 5, 5 ] ) ).toEqual( [ 2, 3 ] )
    expect( applyTransform( H, [ 5, 5 ], [ 5, 5 ] ) ).toEqual( [ 7, 8 ] )
  } )

  test( "buildTransform / applyTransform: affine is 0..1 on both sides", () => {
    const H = buildTransform( "affine", [ 2, 0, 0.1, 0, 2, 0.2 ], 2, [ 10, 10 ] )
    const b = applyTransform( H, [ 1, 1 ], [ 2, 2 ] )
    expect( b[0] ).toBeCloseTo( 11 ); expect( b[1] ).toBeCloseTo( 12 )
  } )

  // Through 0..1 and back, 1/49*49 is just below 1.
  test( "a bare nearest blit copies a buffer of any size exactly", () => {
    for ( let n = 1; n <= 300; n++ ) {
      const from = Array.from( { length: n }, ( _, i ) => i ), d = mk( [ n ] )
      Blit( d, mk( [ n ], from ), { filter: [ "nearest" ] } )
      expect( d.data ).toEqual( from )
    }
  } )

  test( "an affine whose positions are whole pixels takes those pixels", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 3, 3 ], srcData ), { mode: "affine", matrix: [ 10, 11, 12, 13, 14, 15 ], filter: [ "nearest" ] } )
    // x = 10i + 11j, y = 13i + 14j, both mod 3
    expect( d.data ).toEqual( [ 1, 5, 9, 9, 1, 5, 5, 9, 1 ] )
  } )

  // 4/3 source texels a cell, in two taps 1/3 to each side: 2 + 4/3 - 1/3 is 3.
  test( "a tap that rounding leaves just below a texel takes that texel", () => {
    const d = mk( [ 3, 3 ] )
    Blit( d, mk( [ 2, 3 ], [ 1, 2, 3, 4, 5, 6 ] ), { mode: "affine", matrix: [ 2, 0, 1, 0, 1, 0 ], filter: [ "add" ] } )
    expect( d.data ).toEqual( [ 3, 4, 3, 7, 8, 7, 11, 12, 11 ] )
  } )
} )
