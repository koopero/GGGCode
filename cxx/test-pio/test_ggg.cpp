#include <unity.h>
#include <string>
#include <cstring>
#include <cstdlib>
#include <cctype>
#include <vector>
#include <type_traits>
#include "Normal.h"
#include "Matrix.h"
#include "ggg.h"
#include "Print.h"
#include "MatrixCommands.h"
#include "DocCommands.h"
#include "FlowCommands.h"
#include "StreamCommands.h"
#include "Sample.h"
#include "Blit.h"
#include "Convolve.h"
#include "Map.h"
#include "ggg/ScaledMath.h"
#include "gen/conformance_cases.h"

// Test functions
void test_norm_compare() {
  float OneA = 1;
  float TwoA = 2;
  NormalizedNumber<int16_t, 400, int32_t> OneB(1);
  NormalizedNumber<uint8_t, 200, int32_t> OneC(1);
  NormalizedNumber<int16_t, 400, int32_t> TwoB(2);
  NormalizedNumber<uint8_t, 200, int32_t> TwoC(2);
  
  TEST_ASSERT( OneA == OneA );
  TEST_ASSERT( OneA == OneB );
  TEST_ASSERT( OneA == OneC );
  TEST_ASSERT( OneB == OneA );
  TEST_ASSERT( OneB == OneB );
  TEST_ASSERT( OneB == OneC );
  TEST_ASSERT( OneC == OneA );
  TEST_ASSERT( OneC == OneB );
  TEST_ASSERT( OneC == OneC );

  TEST_ASSERT( OneA != TwoA );
  TEST_ASSERT( OneA != TwoB );
  TEST_ASSERT( OneA != TwoC );
  TEST_ASSERT( OneB != TwoA );
  TEST_ASSERT( OneB != TwoB );
  TEST_ASSERT( OneB != TwoC );
  TEST_ASSERT( OneC != TwoA );
  TEST_ASSERT( OneC != TwoB );
  TEST_ASSERT( OneC != TwoC );

  TEST_ASSERT( TwoA > OneA );
  TEST_ASSERT( TwoA > OneB );
  TEST_ASSERT( TwoA > OneB );
  TEST_ASSERT( TwoB > OneA );
  TEST_ASSERT( TwoB > OneB );
  TEST_ASSERT( TwoB > OneC );
  TEST_ASSERT( TwoC > OneA );
  TEST_ASSERT( TwoC > OneB );
  TEST_ASSERT( TwoC > OneC );

  TEST_ASSERT( TwoA >= OneA );
  TEST_ASSERT( TwoA >= OneB );
  TEST_ASSERT( TwoA >= OneB );
  TEST_ASSERT( TwoB >= OneA );
  TEST_ASSERT( TwoB >= OneB );
  TEST_ASSERT( TwoB >= OneC );
  TEST_ASSERT( TwoC >= OneA );
  TEST_ASSERT( TwoC >= OneB );
  TEST_ASSERT( TwoC >= OneC );
  TEST_ASSERT( OneA >= OneA );
  TEST_ASSERT( OneA >= OneB );
  TEST_ASSERT( OneA >= OneB );
  TEST_ASSERT( OneB >= OneA );
  TEST_ASSERT( OneB >= OneB );
  TEST_ASSERT( OneB >= OneC );
  TEST_ASSERT( OneC >= OneA );
  TEST_ASSERT( OneC >= OneB );
  TEST_ASSERT( OneC >= OneC );

  TEST_ASSERT( OneA < TwoA );
  TEST_ASSERT( OneA < TwoB );
  TEST_ASSERT( OneA < TwoB );
  TEST_ASSERT( OneB < TwoA );
  TEST_ASSERT( OneB < TwoB );
  TEST_ASSERT( OneB < TwoC );
  TEST_ASSERT( OneC < TwoA );
  TEST_ASSERT( OneC < TwoB );
  TEST_ASSERT( OneC < TwoC );

  TEST_ASSERT( OneA <= TwoA );
  TEST_ASSERT( OneA <= TwoB );
  TEST_ASSERT( OneA <= TwoB );
  TEST_ASSERT( OneB <= TwoA );
  TEST_ASSERT( OneB <= TwoB );
  TEST_ASSERT( OneB <= TwoC );
  TEST_ASSERT( OneC <= TwoA );
  TEST_ASSERT( OneC <= TwoB );
  TEST_ASSERT( OneC <= TwoC );
  TEST_ASSERT( OneA <= OneA );
  TEST_ASSERT( OneA <= OneB );
  TEST_ASSERT( OneA <= OneB );
  TEST_ASSERT( OneB <= OneA );
  TEST_ASSERT( OneB <= OneB );
  TEST_ASSERT( OneB <= OneC );
  TEST_ASSERT( OneC <= OneA );
  TEST_ASSERT( OneC <= OneB );
  TEST_ASSERT( OneC <= OneC );
}



// Test functions
void test_matrix_int() {
  auto mat1 = ggg::MatrixStatic<int, false, ggg::FloatTraits>({2, 2, 2});
  mat1.allocate();
  mat1.write( { 100, 200, 300 } );
  mat1.write( 333, 2 );
  mat1.write( 444, { 1, 1 } );
  mat1.write( {5, 6, 7 }, { 0,0,1} );

  TEST_ASSERT_EQUAL_INT(8, mat1.size);
  TEST_ASSERT_EQUAL_INT(100, mat1.readNumber({0, 0}));
  TEST_ASSERT_EQUAL_INT(200, mat1.readNumber({1, 0}));
  TEST_ASSERT_EQUAL_INT(333, mat1.readNumber({0, 1}));
  TEST_ASSERT_EQUAL_INT(444, mat1.readNumber({1, 1}));
  TEST_ASSERT_EQUAL_INT(5, mat1.readNumber({0, 0, 1}));
}

void test_matrix_norm() {
  auto mat1 =
    ggg::MatrixStatic<NormalizedNumber<int16_t, 100, int32_t>, false, ggg::FloatTraits>(
      {2, 2, 2}
    );
  mat1.allocate();
  mat1.write( { 10, 20, 30 } );
  mat1.write( 33, 2 );
  mat1.write( 44, { 1, 1 } );
  mat1.write( {0.5, 0.6, -0.7 }, { 0,0,1} );
  mat1.write( 100000, { 1,1,1 } );

  TEST_ASSERT_EQUAL_INT(8, mat1.size);
  TEST_ASSERT_EQUAL_INT(10, mat1.readNumber(0));
  TEST_ASSERT_EQUAL_INT(20, mat1.readNumber(1));
  TEST_ASSERT_EQUAL_INT(33, mat1.readNumber({0, 1}));
  TEST_ASSERT_EQUAL_INT(44, mat1.readNumber({1, 1}));
  TEST_ASSERT_EQUAL_FLOAT(0.5, mat1.readNumber({0, 0, 1}));
  TEST_ASSERT_EQUAL_FLOAT(0.6, mat1.readNumber({1, 0, 1}));
  TEST_ASSERT_EQUAL_FLOAT(-0.7, mat1.readNumber({0, 1, 1}));

  // Clamping
  TEST_ASSERT_EQUAL_FLOAT( 327.67, mat1.readNumber({1, 1, 1}));

}

// A minimal duck-typed vector (num_of_components + operator[]) standing in for a
// caller's swizzle vecN, to exercise Matrix::read/writeVec without pulling a
// vector library into GGG.
template <int N>
struct TestVec {
  static const int num_of_components = N;
  float v[N];
  TestVec() { for ( int i = 0; i < N; i++ ) v[i] = 0; }
  float & operator[]( int i ) { return v[i]; }
  const float & operator[]( int i ) const { return v[i]; }
};

void test_matrix_vec() {
  // dim[0] = 3 components, dim[1] = 2 cells -> size 6.
  auto m = ggg::Matrix<float, false, ggg::FloatTraits>( {3, 2} );
  m.allocate();

  TestVec<3> a; a[0] = 1; a[1] = 2; a[2] = 3;
  TEST_ASSERT_EQUAL_INT( 3, m.writeIndexVec( a, 0 ) );   // cell 0 first component at index 0
  TestVec<3> b; b[0] = 4; b[1] = 5; b[2] = 6;
  m.writeVec( b, 1 );                                     // cell 1 base = 1*3 = 3

  TEST_ASSERT_EQUAL_FLOAT( 1, m.readNumber( 0 ) );
  TEST_ASSERT_EQUAL_FLOAT( 6, m.readNumber( 5 ) );

  TestVec<3> r = m.readIndexVec<TestVec<3>>( 0 );
  TEST_ASSERT_EQUAL_FLOAT( 1, r[0] );
  TEST_ASSERT_EQUAL_FLOAT( 3, r[2] );

  TestVec<3> r2 = m.readVec<TestVec<3>>( 1 );             // cell 1
  TEST_ASSERT_EQUAL_FLOAT( 4, r2[0] );
  TEST_ASSERT_EQUAL_FLOAT( 6, r2[2] );

  // Scalar overload (read): a single component (arithmetic type).
  float sc = m.readIndexVec<float>( 5 );
  TEST_ASSERT_EQUAL_FLOAT( 6, sc );

  // Wider V than the matrix has components: the extra lane is left untouched.
  TestVec<4> wide; wide[3] = 99;
  wide = m.readIndexVec<TestVec<4>>( 0, wide );
  TEST_ASSERT_EQUAL_FLOAT( 1, wide[0] );
  TEST_ASSERT_EQUAL_FLOAT( 3, wide[2] );
  TEST_ASSERT_EQUAL_FLOAT( 99, wide[3] );

  // Scalar overload (write): mutates a single component -- done last so it does
  // not disturb the reads above.
  m.writeVec( 7.0f, 0 );                                  // cell 0, component 0
  TEST_ASSERT_EQUAL_FLOAT( 7, m.readNumber( 0 ) );

  // Storage != caller element type: a normalized-int16 matrix round-trips via
  // float lanes, proving the accessor is storage-agnostic (converts through the
  // element assignment, not a raw copy).
  auto mn = ggg::Matrix<NormalizedNumber<int16_t, 100, int32_t>, false, ggg::FloatTraits>( {2, 1} );
  mn.allocate();
  TestVec<2> nv; nv[0] = 0.5; nv[1] = -0.25;
  mn.writeIndexVec( nv, 0 );
  TestVec<2> nr = mn.readIndexVec<TestVec<2>>( 0 );
  TEST_ASSERT_EQUAL_FLOAT( 0.5, nr[0] );
  TEST_ASSERT_EQUAL_FLOAT( -0.25, nr[1] );
}



void test_fixed_presets() {
  using ggg::FixedQ8_8;
  using ggg::FixedQ24_8;

  // Q8.8 matrix: 1.0 -> raw 256.
  auto m = ggg::Matrix<FixedQ8_8, false, ggg::FixedQ8_8Traits>( {1, 3} );
  m.allocate();
  m.write( { 1, 2, 3 } );
  TEST_ASSERT_EQUAL_INT( 256, m.readNumber( 0 ).raw() );
  TEST_ASSERT_EQUAL_INT( 768, m.readNumber( 2 ).raw() );

  // Arithmetic + decimal rendering through NumberOps (no float involved).
  FixedQ8_8 half = FixedQ8_8( 3 ) / FixedQ8_8( 2 );          // 1.5 -> raw 384
  TEST_ASSERT_EQUAL_INT( 384, half.raw() );
  TEST_ASSERT_EQUAL_STRING( "1.5", ggg::NumberOps<FixedQ8_8>::format( half ).c_str() );
  const FixedQ8_8 q8pi = ggg::NumberOps<FixedQ8_8>::pi();
  TEST_ASSERT_INT_WITHIN( 1, 181, ggg::sin( q8pi / FixedQ8_8( 4 ) ).raw() );

  // Q24.8: same 8 fractional bits, wider whole range (int32).
  FixedQ24_8 big = FixedQ24_8( 1000 ) + FixedQ24_8( 1 ) / FixedQ24_8( 4 );  // 1000.25
  TEST_ASSERT_EQUAL_STRING( "1000.25", ggg::NumberOps<FixedQ24_8>::format( big ).c_str() );
}

void test_fixed_math() {
  using Q = ggg::FixedQ16_16;
  const long ONE = 65536;

  // Algebraic (exact).
  TEST_ASSERT_EQUAL_INT( ONE,     ggg::floor( Q(3) / Q(2) ).raw() );      // floor(1.5)=1
  TEST_ASSERT_EQUAL_INT( ONE / 2, ggg::fract( Q(3) / Q(2) ).raw() );      // 0.5
  TEST_ASSERT_EQUAL_INT( 2 * ONE, ggg::abs( Q(-2) ).raw() );
  TEST_ASSERT_EQUAL_INT( -ONE,    ggg::sign( Q(-5) ).raw() );
  TEST_ASSERT_EQUAL_INT( 2 * ONE, ggg::mod( Q(5), Q(3) ).raw() );
  TEST_ASSERT_EQUAL_INT( ONE,     ggg::clamp( Q(5), Q(0), Q(1) ).raw() );
  TEST_ASSERT_EQUAL_INT( 5 * ONE, ggg::mix( Q(0), Q(10), Q(1) / Q(2) ).raw() );
  TEST_ASSERT_EQUAL_INT( ONE / 2, ggg::smoothstep( Q(0), Q(1), Q(1) / Q(2) ).raw() );

  // sqrt.
  TEST_ASSERT_EQUAL_INT( 2 * ONE, ggg::sqrt( Q(4) ).raw() );
  TEST_ASSERT_INT_WITHIN( 8, 92682, ggg::sqrt( Q(2) ).raw() );           // 1.41421 * 65536

  // Circular trig (integer CORDIC). Q16.16 should stay within the shared
  // conformance epsilon (about 7 raw units).
  const Q pi = ggg::NumberOps<Q>::pi();
  const Q quarterPi = pi / Q( 4 );
  TEST_ASSERT_INT_WITHIN( 7, ONE, ggg::sin( pi / Q(2) ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, 0,   ggg::sin( Q(0) ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, ONE, ggg::cos( Q(0) ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, 0,   ggg::sin( pi ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, 46341, ggg::sin( quarterPi ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, quarterPi.raw(), ggg::atan( Q(1) ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, -quarterPi.raw(), ggg::atan( Q(-1) ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, 3 * quarterPi.raw(), ggg::atan2( Q(1), Q(-1) ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, -3 * quarterPi.raw(), ggg::atan2( Q(-1), Q(-1) ).raw() );
  TEST_ASSERT_INT_WITHIN( 7, pi.raw(), ggg::atan2( Q(0), Q(-1) ).raw() );

  // exp2 / log2 at exact (power-of-two) points -> tight; derived exp/log/pow.
  TEST_ASSERT_INT_WITHIN( 16, 8 * ONE, ggg::exp2( Q(3) ).raw() );
  TEST_ASSERT_INT_WITHIN( 16, ONE,     ggg::exp2( Q(0) ).raw() );
  TEST_ASSERT_INT_WITHIN( 16, 3 * ONE, ggg::log2( Q(8) ).raw() );
  TEST_ASSERT_INT_WITHIN( 16, 0,       ggg::log2( Q(1) ).raw() );
  TEST_ASSERT_INT_WITHIN( 64, 1024 * ONE, ggg::pow( Q(2), Q(10) ).raw() );  // 2^10
  TEST_ASSERT_INT_WITHIN( 16, ONE, ggg::exp( Q(0) ).raw() );   // exp(0)=1
  TEST_ASSERT_INT_WITHIN( 16, 0,   ggg::log( Q(1) ).raw() );   // log(1)=0
  // exp2(0.5) = sqrt(2) ~ 1.41421 (poly, looser).
  TEST_ASSERT_INT_WITHIN( 400, 92682, ggg::exp2( Q(1) / Q(2) ).raw() );
}

void test_fixed_sinlut() {
  using Q = ggg::FixedShaderQ16_16;   // float-interop so we can assert vs libm
  const Q pi = ggg::NumberOps<Q>::pi();
  const float tol = 3e-4f;
  TEST_ASSERT_FLOAT_WITHIN( tol,  0.0f, (float) ggg::sinLut( Q( 0 ) ) );
  TEST_ASSERT_FLOAT_WITHIN( tol,  1.0f, (float) ggg::sinLut( pi / Q( 2 ) ) );
  TEST_ASSERT_FLOAT_WITHIN( tol,  0.0f, (float) ggg::sinLut( pi ) );
  TEST_ASSERT_FLOAT_WITHIN( tol, -1.0f, (float) ggg::sinLut( pi + pi / Q( 2 ) ) );
  TEST_ASSERT_FLOAT_WITHIN( tol,  1.0f, (float) ggg::cosLut( Q( 0 ) ) );
  TEST_ASSERT_FLOAT_WITHIN( tol,  0.0f, (float) ggg::cosLut( pi / Q( 2 ) ) );
  // Arbitrary points vs libm, including range reduction and a negative angle.
  for ( float ang = -6.0f; ang <= 6.0f; ang += 0.37f )
    TEST_ASSERT_FLOAT_WITHIN( tol, std::sin( ang ), (float) ggg::sinLut( Q( ang ) ) );
}

// Conformance: run each shared corpus program through the machine and compare
// its output to the TS-produced golden (cxx/test-pio/gen/conformance_cases.h,
// generated by ts/cxx/buildConformance.script.ts).
// Templated on the traits so the SAME corpus can be run against more than one
// NumberType. That is the point of the exercise: a config typedef could swap the
// type, but only a second instantiation proves the seam is real.
template <class T>
struct ConformanceMachineT : public ggg::MachineT<T> {
  using Number = typename T::Number;
  using Matrix = ggg::Matrix<Number, false, T>;

  std::string out;
  unsigned subsystemMask =
    ggg_conformance::GGGPX | ggg_conformance::GGGTX |
    ggg_conformance::GGGGX | ggg_conformance::GGGDX;
  void write( const ggg::String &s ) override { out += s; }

  void setupFor( unsigned needs ) {
    subsystemMask = needs;
    setup();
  }

  void setup() override {
    if ( subsystemMask & ggg_conformance::GGGPX ) {
      this->addCommand( new ggg::PrintNumbersT<T>() );
      this->addCommand( new ggg::PrintStringT<T>() );
    }
    if ( subsystemMask & ggg_conformance::GGGTX ) {
      this->addCommand( new ggg::ProcedureInitT<T>() );
      this->addCommand( new ggg::BlockEndT<T>() );
      this->addCommand( new ggg::ProcedureRunT<T>() );
      this->addCommand( new ggg::ConditionalT<T>() );
      this->addCommand( new ggg::AsyncExportT<T>() );
      this->addCommand( new ggg::ProcedureReadT<T>() );
      this->addCommand( new ggg::LabelT<T>() );
      this->addCommand( new ggg::JumpT<T>() );
    }
    if ( subsystemMask & ggg_conformance::GGGGX ) {
      this->addCommand( new ggg::MatrixWriteT<T>() );
      this->addCommand( new ggg::MatrixReadT<T>() );
      this->addCommand( new ggg::MatrixWatchT<T>() );
      this->addCommand( new ggg::MatrixInitT<T>() );
      this->addCommand( new ggg::MatrixListT<T>() );
      this->addCommand( new ggg::MatrixBlitT<T>() );
      this->addCommand( new ggg::MatrixConvolveT<T>() );
      this->addCommand( new ggg::MatrixMapT<T>() );
    }
    if ( subsystemMask & ggg_conformance::GGGSX ) {
      this->addCommand( new ggg::StreamListT<T>() );
      this->addCommand( new ggg::StreamReadT<T>() );
      this->addCommand( new ggg::StreamDrainT<T>() );
      this->addCommand( new ggg::StreamPushT<T>() );
      this->addCommand( new ggg::StreamPeekT<T>() );
      this->addCommand( new ggg::StreamDescribeT<T>() );
      this->addCommand( new ggg::StreamOpenT<T>() );
    }
    if ( subsystemMask & ggg_conformance::GGGAX ) {
      this->addCommand( new ggg::TextJoinT<T>() );
      this->addCommand( new ggg::TextSplitT<T>() );
      this->addCommand( new ggg::TextFitT<T>() );
      this->addCommand( new ggg::TextIsT<T>() );
      this->addCommand( new ggg::TextWhichT<T>() );
      this->addCommand( new ggg::TextNumberT<T>() );
      this->addCommand( new ggg::TextLengthT<T>() );
    }
    if ( subsystemMask & ggg_conformance::GGGDX ) {
      this->addCommand( new ggg::LanguageDescriptionT<T>() );
      this->addCommand( new ggg::LanguageBasicsT<T>() );
      this->addCommand( new ggg::CommandsListT<T>() );
      this->addCommand( new ggg::EnumsListT<T>() );
      this->addCommand( new ggg::ControlsListT<T>() );
    }
    // A fixed register "r" = [10,20,30] so reference cases ($r) have data.
    auto *reg = new Matrix( {3} );
    reg->allocate();
    reg->name = "r";
    reg->writeScalarFloat( 10, 0 );
    reg->writeScalarFloat( 20, 1 );
    reg->writeScalarFloat( 30, 2 );
    this->addRegister( reg );
    // A 2x3 register "m" for offset references ($m@[...]), where the shape (and
    // thus the per-axis strides) is what's under test.
    auto *mat = new Matrix( {2,3} );
    mat->allocate();
    mat->name = "m";
    for ( int i = 0; i < 6; i++ ) mat->writeScalarFloat( 10 + i, i );
    this->addRegister( mat );
    // Blit (G40) fixtures: source "bs" = 3x3 [1..9], destination "bd" = 3x3
    // zeroed (read back via G10 to compare the transform result).
    auto *bs = new Matrix( {3,3} );
    bs->allocate();
    bs->name = "bs";
    for ( int i = 0; i < 9; i++ ) bs->writeScalarFloat( i + 1, i );
    this->addRegister( bs );
    auto *bd = new Matrix( {3,3} );
    bd->allocate();
    bd->name = "bd";
    this->addRegister( bd );
    // Small indices "i" = [2,0,1] for references inside subscripts ($r[$i[0]]).
    auto *ix = new Matrix( {3} );
    ix->allocate();
    ix->name = "i";
    ix->writeScalarFloat( 2, 0 );
    ix->writeScalarFloat( 0, 1 );
    ix->writeScalarFloat( 1, 2 );
    this->addRegister( ix );
    // Convolve (G41) fixtures, all zeroed and filled by G20 in each case (this
    // machine has no G30): kernels "k" 3x3, "kx" [3], "ky" [1,3], "k1" [1];
    // scratch "bt" 3x3; channel source/destination "cs"/"cd" 2x3.
    const std::pair<const char *, ggg::DimType> zeroed[] = {
      { "k", {3,3} }, { "kx", {3} }, { "ky", {1,3} }, { "k1", {1} },
      { "bt", {3,3} }, { "cs", {2,3} }, { "cd", {2,3} },
    };
    for ( const auto &z : zeroed ) {
      auto *zm = new Matrix( z.second );
      zm->allocate();
      zm->name = z.first;
      this->addRegister( zm );
    }
    // Map (G42) fixtures: "t3" [2,3,3] = 2 channels over 3x3, channel 0 =
    // 1+x+3y and channel 1 ten times that; "q" [4,3] a zeroed 4-channel source.
    auto *t3 = new Matrix( {2,3,3} );
    t3->allocate();
    t3->name = "t3";
    for ( int cell = 0; cell < 9; cell++ ) {
      t3->writeScalarFloat( cell + 1, cell * 2 );
      t3->writeScalarFloat( ( cell + 1 ) * 10, cell * 2 + 1 );
    }
    this->addRegister( t3 );
    auto *q = new Matrix( {4,3} );
    q->allocate();
    q->name = "q";
    this->addRegister( q );
  }
};

using ConformanceMachine = ConformanceMachineT<ggg::DefaultTraits>;

static std::string conformanceStrip( std::string s ) {
  size_t e = s.size();
  while ( e > 0 && s[e-1] == '\n' ) e--;
  return s.substr( 0, e );
}

// Tokenize one output line while honoring quoted strings and comments. This
// prevents numeric-looking source inside a D2 V"..." example from being decoded
// as conformance data.
static std::vector<std::string> outputArgs( const std::string &line ) {
  std::vector<std::string> args;
  std::string arg;
  bool quoted = false, escaped = false;
  for ( char ch : line ) {
    if ( escaped ) {
      arg += ch;
      escaped = false;
    } else if ( quoted && ch == (char) ggg::GGG::Escape ) {
      arg += ch;
      escaped = true;
    } else if ( ch == (char) ggg::GGG::Quote ) {
      arg += ch;
      quoted = !quoted;
    } else if ( !quoted && ch == (char) ggg::GGG::Comment ) {
      break;
    } else if ( !quoted && ( ch == ' ' || ch == '\t' || ch == '\r' ) ) {
      if ( !arg.empty() ) args.push_back( arg );
      arg.clear();
    } else {
      arg += ch;
    }
  }
  if ( !arg.empty() ) args.push_back( arg );
  return args;
}

// Decode a rendered output back into its numeric value stream + control
// responses. Mirrors decodeOutput() in ts/cxx/cases.ts.
struct Decoded { std::vector<float> values; std::vector<std::string> statuses; };

static Decoded decodeOutput( const std::string &text ) {
  Decoded d;
  size_t start = 0;
  while ( true ) {
    size_t nl = text.find( '\n', start );
    std::string line = ( nl == std::string::npos ) ? text.substr( start ) : text.substr( start, nl - start );
    if ( !line.empty() ) {
      if ( line[0] == ggg::GGG::Okay ) {
        // Canonicalize to OK / OZ (mirrors decodeOutput in ts/cxx/cases.ts):
        // failure is signalled by an F<code> arg before any comment, not by the
        // echoed id.
        bool failed = false;
        for ( const auto &arg : outputArgs( line ) ) {
          if ( !arg.empty() && arg[0] == (char) ggg::GGG::Failure ) { failed = true; break; }
        }
        d.statuses.push_back( failed ? "OZ" : "OK" );
      } else {
        for ( const auto &arg : outputArgs( line ) ) {
          // A backtick string runs to the end of the line: nothing after it is
          // another arg (T-13 V`P10 V1 carries "P10 V1" as text, not a value).
          if ( arg.size() > 1 && arg[1] == ggg::GGG::StringToEOL ) break;
          // value slot only (V Value); skip addresses/metadata + the echoed G
          // command, matching decodeOutput() in ts/cxx/cases.ts.
          if ( arg.size() > 1 && arg[0] == ggg::GGG::Value
              && arg[1] != ggg::GGG::Quote
              && arg[1] != ggg::GGG::StringToEOL ) {
            std::string data = arg.substr( 1 );          // drop the leading code char
            size_t b = 0;
            while ( true ) {
              size_t comma = data.find( ',', b );
              std::string piece = ( comma == std::string::npos ) ? data.substr( b ) : data.substr( b, comma - b );
              // Hex lists (0G/0I raw, 0H/0J normalized) as emitted by G10 E,
              // mirroring the ParseData path in ts/cxx/cases.ts decodeOutput.
              char letter = piece.size() > 1 && piece[0] == '0' ? (char) toupper( piece[1] ) : 0;
              if ( letter == 'G' || letter == 'I' || letter == 'H' || letter == 'J' ) {
                const size_t digits = ( letter == 'G' || letter == 'H' ) ? 2 : 1;
                const float div = letter == 'H' ? 255.0f : letter == 'J' ? 15.0f : 1.0f;
                for ( size_t p = 2; p + digits <= piece.size(); p += digits ) {
                  long n = strtol( piece.substr( p, digits ).c_str(), nullptr, 16 );
                  d.values.push_back( (float) n / div );
                }
              } else if ( !piece.empty() ) {
                char *end = nullptr;
                float v = strtof( piece.c_str(), &end );
                if ( end != piece.c_str() ) d.values.push_back( v );
              }
              if ( comma == std::string::npos ) break;
              b = comma + 1;
            }
          }
        }
      }
    }
    if ( nl == std::string::npos ) break;
    start = nl + 1;
  }
  return d;
}

// One host push, as ts/cxx/conformance.ts applies it: hex bytes, then text,
// then the end of the source.
template <class T>
static void applyConformancePush( ggg::MachineT<T> &machine, const ggg_conformance::Push &push ) {
  if ( push.bytes ) {
    std::vector<uint8_t> bytes;
    for ( const char *h = push.bytes; h[0] && h[1]; h += 2 ) {
      const char pair[3] = { h[0], h[1], 0 };
      bytes.push_back( (uint8_t) strtol( pair, nullptr, 16 ) );
    }
    ggg::streamPush<T>( &machine, push.source, bytes.data(), bytes.size() );
  }
  if ( push.text ) ggg::streamPushText<T>( &machine, push.source, push.text );
  if ( push.end ) ggg::streamEnd<T>( &machine, push.source );
}

template <class T>
static void runConformance(
  bool requireExactOutput = true,
  bool includeFloatRequired = true,
  int *skippedForFloat = nullptr
) {
  for ( int i = 0; i < ggg_conformance::caseCount; i++ ) {
    const auto &c = ggg_conformance::cases[i];
    if ( c.requiresFloat && !includeFloatRequired ) {
      if ( skippedForFloat ) ( *skippedForFloat )++;
      continue;
    }
    ConformanceMachineT<T> machine;
    machine.setupFor( c.needs );
    // gggsx host pushes: every source a case pushes to is offered first.
    for ( int k = 0; k < c.pushCount; k++ ) ggg::offerStream<T>( &machine, c.pushes[k].source, false );
    machine.run( c.program );
    // Async (T12) cases: the host drives the clock, so replay the same poll
    // times the TS reference used when the golden was generated. Pushes land
    // just before the first poll at their time, in order.
    std::vector<bool> pushed( c.pushCount, false );
    for ( int k = 0; k < c.pollCount; k++ ) {
      for ( int p = 0; p < c.pushCount; p++ ) {
        if ( pushed[p] || c.pushes[p].at != c.polls[k] ) continue;
        pushed[p] = true;
        applyConformancePush<T>( machine, c.pushes[p] );
      }
      machine.poll( c.polls[k] );
    }
    std::string got = conformanceStrip( machine.out );
    Decoded d = decodeOutput( got );
    // value-tolerance contract
    TEST_ASSERT_EQUAL_INT_MESSAGE( c.valueCount, (int) d.values.size(), c.name );
    for ( int k = 0; k < c.valueCount && k < (int) d.values.size(); k++ ) {
      TEST_ASSERT_FLOAT_WITHIN_MESSAGE( (float) ggg_conformance::EPSILON, (float) c.values[k], d.values[k], c.name );
    }

    // control status: "" => no response; a comma list ("OK,OK,OZ") => each
    // response in order; else every response equals status
    if ( c.status[0] == '\0' ) {
      TEST_ASSERT_EQUAL_INT_MESSAGE( 0, (int) d.statuses.size(), c.name );
    } else if ( strchr( c.status, ',' ) ) {
      std::string joined;
      for ( size_t k = 0; k < d.statuses.size(); k++ ) {
        if ( k ) joined += ",";
        joined += d.statuses[k];
      }
      TEST_ASSERT_EQUAL_STRING_MESSAGE( c.status, joined.c_str(), c.name );
    } else {
      TEST_ASSERT_TRUE_MESSAGE( d.statuses.size() > 0, c.name );
      for ( const auto &s : d.statuses ) TEST_ASSERT_EQUAL_STRING_MESSAGE( c.status, s.c_str(), c.name );
    }

    // opt-in byte exactness, where formatting itself is the test
    if ( requireExactOutput && c.expected )
      TEST_ASSERT_EQUAL_STRING_MESSAGE( c.expected, got.c_str(), c.name );
  }
}

void test_conformance() {
  runConformance<ggg::FloatTraits>();
}

// The seam itself, checked at compile time. runConformance<DoubleTraits> below
// proves the tree BEHAVES under a substituted NumberType; these prove the
// substitution is real rather than two names for one float machine. Note that
// the corpus alone could not tell the difference: output renders at six
// significant digits, which hides the extra width.
static_assert( sizeof( ggg::MachineT<ggg::FloatTraits>::Number ) == 4, "float traits" );
static_assert( sizeof( ggg::MachineT<ggg::DoubleTraits>::Number ) == 8, "double traits" );
static_assert( sizeof( ggg::MachineT<ggg::FixedTraits>::Number ) == 4, "fixed traits" );
static_assert( !std::is_same<ggg::MachineT<ggg::FloatTraits>,
                             ggg::MachineT<ggg::DoubleTraits>>::value,
               "the two instantiations are distinct types" );
static_assert( !std::is_convertible<double, ggg::FixedTraits::Number>::value,
               "fixed machine numbers cannot silently enter through double" );
static_assert( !std::is_convertible<ggg::FixedTraits::Number, double>::value,
               "fixed machine numbers cannot silently leave through double" );
static_assert( std::is_same<ggg::DefaultTraits, ggg::FloatTraits>::value,
               "single-precision float is the default backend" );
// ...and the legacy alias names that default configuration.
static_assert( std::is_same<ggg::Machine, ggg::MachineT<ggg::DefaultTraits>>::value,
               "ggg::Machine is the default instantiation" );

// The whole corpus again on a machine whose NumberType is double. If the
// abstraction leaked -- a float hidden in a signature, a NumberType that should
// have been T::Number -- this either fails to compile or drifts outside the
// value tolerance.
void test_conformance_double() {
  runConformance<ggg::DoubleTraits>();
}

void test_conformance_fixed() {
  // Fixed-point quantization may render a longer decimal spelling than the
  // reference, so this uses the corpus's numeric tolerance + control responses
  // but deliberately skips its opt-in byte-exact formatting assertions and
  // cases explicitly marked as requiring an IEEE floating backend.
  int skippedForFloat = 0;
  runConformance<ggg::FixedTraits>( false, false, &skippedForFloat );
  TEST_ASSERT_EQUAL_INT( 5, skippedForFloat );
}

struct FixedPrintMachine : public ggg::MachineT<ggg::FixedTraits> {
  std::string out;
  void write( const ggg::String &s ) override { out += s; }
  void setup() override {
    this->addCommand( new ggg::PrintNumbersT<ggg::FixedTraits>() );
  }
};

// gggsx host binding (mirrors ts-test/gggsxHost.test.ts): sources decode
// pushed bytes and text, sinks encode what a program pushes, and a name holds
// one stream. Conformance cases cover sources through `pushes:`; sinks and the
// host hooks are only reachable from here.
struct StreamHostMachine : public ggg::RuntimeT<> {
  std::string out;
  std::vector<std::string> binds, sinks;
  void write( const ggg::String &s ) override { out += s; }
  void onStreamBind( const ggg::String &name, bool sink ) override { binds.push_back( name + ( sink ? ":sink" : ":source" ) ); }
  void onStreamSink( const ggg::String &name ) override { sinks.push_back( name ); }
  StreamHostMachine() {
    ggg::offerStream( this, "in", false );
    ggg::offerStream( this, "out", true );
  }
  std::string go( const std::string &program ) { out.clear(); run( program + "\n" ); return out; }
  std::vector<float> values( const char *name ) {
    std::vector<float> v;
    ggg::Stream *s = ggg::boundStream( this, name );
    for ( ggg::Index i = 0; s && i < s->available; i++ ) v.push_back( (float) s->at( i ) );
    return v;
  }
  bool pushText( const char *text ) { return ggg::streamPushText( this, "in", text ); }
  bool pushBytes( std::vector<uint8_t> b ) { return ggg::streamPush( this, "in", b.data(), b.size() ); }
  std::vector<uint8_t> pull( long max = -1 ) { std::vector<uint8_t> b; ggg::streamPull( this, "out", b, max ); return b; }
};

static void assertStreamValues( const std::vector<float> &want, const std::vector<float> &got, const char *what ) {
  TEST_ASSERT_EQUAL_INT_MESSAGE( (int) want.size(), (int) got.size(), what );
  for ( size_t i = 0; i < want.size() && i < got.size(); i++ )
    TEST_ASSERT_FLOAT_WITHIN_MESSAGE( 1e-4f, want[i], got[i], what );
}

static void assertStreamBytes( const std::vector<uint8_t> &want, const std::vector<uint8_t> &got, const char *what ) {
  TEST_ASSERT_EQUAL_INT_MESSAGE( (int) want.size(), (int) got.size(), what );
  for ( size_t i = 0; i < want.size() && i < got.size(); i++ )
    TEST_ASSERT_EQUAL_INT_MESSAGE( want[i], got[i], what );
}

void test_stream_host_sources() {
  {
    StreamHostMachine m;   // a refused push leaves the decoder as it was
    m.go( "S30 L\"s\" M\"in\" S2" );
    TEST_ASSERT_TRUE( m.pushText( "1,2" ) );
    assertStreamValues( { 1 }, m.values( "in" ), "first push" );
    TEST_ASSERT_FALSE( m.pushText( "3,4," ) );
    assertStreamValues( { 1 }, m.values( "in" ), "refused push" );
    m.go( "S15 R\"s\"" );
    TEST_ASSERT_TRUE( m.pushText( "3,4," ) );
    assertStreamValues( { 23, 4 }, m.values( "in" ), "waiting token joins" );
  }
  {
    StreamHostMachine m;   // a UTF-8 character split across pushes waits
    m.go( "S30 L\"s\" M\"in\" S8" );
    TEST_ASSERT_TRUE( m.pushBytes( { 0xcf } ) );
    TEST_ASSERT_TRUE( m.pushBytes( { 0x80, ',' } ) );
    assertStreamValues( { 3.14159265f }, m.values( "in" ), "split pi" );
  }
  {
    StreamHostMachine m;   // tokens that are not numbers are skipped
    m.go( "S30 L\"s\" M\"in\" S8" );
    m.pushText( "1 abc 0X10\nK -.5e1 1. 1.e1 0G0a0b " );
    assertStreamValues( { 1, 16, 1, -5, 1, 10, 10, 11 }, m.values( "in" ), "token forms" );
  }
  {
    StreamHostMachine m;   // bytes by encoding; storage applies as to S20
    m.go( "S30 L\"s\" M\"in\" T255 E\"0G\" S8" );
    m.pushBytes( { 7, 200 } );
    assertStreamValues( { 7, 200 }, m.values( "in" ), "0G bytes" );
    m.go( "S30 L\"s\" E\"0I\"" );
    m.pushBytes( { 0x5a } );
    assertStreamValues( { 5, 10 }, m.values( "in" ), "0I bytes" );
    m.go( "S30 L\"s\" T0 E\"0J\"" );
    m.pushBytes( { 0xf0 } );
    assertStreamValues( { 1, 0 }, m.values( "in" ), "0J bytes" );
  }
  {
    StreamHostMachine m;   // nothing bound: refused
    uint8_t one = 1;
    TEST_ASSERT_FALSE( ggg::streamPush( &m, "in", &one, 1 ) );
    TEST_ASSERT_FALSE( ggg::streamEnd( &m, "in" ) );
  }
  {
    StreamHostMachine m;   // end reads a waiting number and marks the end
    m.go( "S30 L\"s\" M\"in\" S8" );
    m.pushText( "5,6" );
    TEST_ASSERT_TRUE( ggg::streamEnd( &m, "in" ) );
    assertStreamValues( { 5, 6 }, m.values( "in" ), "end flushes" );
    TEST_ASSERT_TRUE( ggg::boundStream( &m, "in" )->ended );
    TEST_ASSERT_FALSE( m.pushText( "7," ) );
  }
}

void test_stream_host_sinks() {
  {
    StreamHostMachine m;   // decimal: one value per line; pulling drains
    m.go( "S30 L\"o\" M\"out\" S8\nS20 R\"o\" V1,0.5,-2" );
    std::vector<uint8_t> b = m.pull();
    TEST_ASSERT_EQUAL_STRING( "1\n0.5\n-2\n", std::string( b.begin(), b.end() ).c_str() );
    TEST_ASSERT_EQUAL_INT( 0, (int) ggg::boundStream( &m, "out" )->available );
  }
  {
    StreamHostMachine m;   // 0G and 0H: one byte a value, floored and clamped
    m.go( "S30 L\"o\" M\"out\" E\"0G\" S8\nS20 R\"o\" V1,200,300,-5,2.7" );
    assertStreamBytes( { 1, 200, 255, 0, 2 }, m.pull(), "0G pull" );
    m.go( "S30 L\"o\" E\"0H\"\nS20 R\"o\" V0,0.5,1,2" );
    assertStreamBytes( { 0, 127, 255, 255 }, m.pull(), "0H pull" );
    // 3/255 printed with 6 digits is still 3, as S10 E has it.
    m.go( "S20 R\"o\" V0.0117647" );
    assertStreamBytes( { 3 }, m.pull(), "0H rounding" );
  }
  {
    StreamHostMachine m;   // 0I and 0J: two values a byte; an odd one waits
    m.go( "S30 L\"o\" M\"out\" E\"0I\" S8\nS20 R\"o\" V5,10,15" );
    assertStreamBytes( { 0x5a }, m.pull(), "0I pull" );
    assertStreamValues( { 15 }, m.values( "out" ), "odd value waits" );
    m.go( "S20 R\"o\" V0" );
    assertStreamBytes( { 0xf0 }, m.pull(), "0I pair" );
    m.go( "S30 L\"o\" E\"0J\"\nS20 R\"o\" V1,0.5" );
    assertStreamBytes( { 0xf7 }, m.pull(), "0J pull" );
  }
  {                          // every byte comes back out as it went in
    std::vector<uint8_t> all;
    for ( int i = 0; i < 256; i++ ) all.push_back( (uint8_t) i );
    for ( const char *how : { "T\"UNorm8\" E\"0H\"", "E\"0H\"", "E\"0J\"", "T\"Uint8\" E\"0G\"" } ) {
      StreamHostMachine m;
      m.limits.maxStream = 512;
      m.go( ggg::String( "S30 L\"s\" M\"in\" S512 " ) + how );
      TEST_ASSERT_TRUE( m.pushBytes( all ) );
      std::vector<uint8_t> back;
      ggg::streamPull( &m, "in", back );
      assertStreamBytes( all, back, how );
    }
  }
  {
    StreamHostMachine m;   // pull takes at most max values
    m.go( "S30 L\"o\" M\"out\" E\"0G\" S8\nS20 R\"o\" V1,2,3" );
    assertStreamBytes( { 1, 2 }, m.pull( 2 ), "pull max" );
    assertStreamBytes( { 3 }, m.pull(), "pull rest" );
  }
  {
    StreamHostMachine m;   // a push into a sink tells the host; an empty one doesn't
    m.go( "S30 L\"o\" M\"out\" S8\nS20 R\"o\" V1\nS20 R\"o\" G1" );
    TEST_ASSERT_EQUAL_INT( 1, (int) m.sinks.size() );
    TEST_ASSERT_EQUAL_STRING( "out", m.sinks[0].c_str() );
  }
}

void test_stream_host_text() {
  const auto texts = []( StreamHostMachine &m, const char *name ) {
    ggg::String all;
    auto *stream = ggg::boundStream( &m, name );
    for ( ggg::Index i = 0; i < stream->available; i++ ) all += "[" + stream->textAt( i ) + "]";
    return all;
  };
  {
    StreamHostMachine m;   // lines, whatever the encoding, split anywhere
    m.go( "S30 L\"s\" M\"in\" S4 T\"Text\" E\"0G\"" );
    TEST_ASSERT_TRUE( m.pushBytes( { 0xe2, 0x98 } ) );
    TEST_ASSERT_TRUE( m.pushBytes( { 0x83, '\r', '\n', 'b' } ) );
    TEST_ASSERT_EQUAL_STRING( "[\xE2\x98\x83]", texts( m, "in" ).c_str() );
    TEST_ASSERT_FALSE( m.pushText( "1\n2\n3\n4\n" ) );   // four into three
    TEST_ASSERT_TRUE( ggg::streamPushTexts( &m, "in", { "x\ny", "" } ) );
    TEST_ASSERT_TRUE( ggg::streamEnd( &m, "in" ) );       // "b" was waiting
    TEST_ASSERT_EQUAL_STRING( "[\xE2\x98\x83][x\ny][][b]", texts( m, "in" ).c_str() );
  }
  {
    StreamHostMachine m;   // a line that never ends is not kept for ever
    m.limits.maxLineLength = 100;
    m.go( "S30 L\"s\" M\"in\" S4 T\"Text\"" );
    for ( int i = 0; i < 50; i++ ) m.pushText( ggg::String( 40, 'x' ).c_str() );
    TEST_ASSERT_LESS_THAN( 110, (int) ggg::boundStream( &m, "in" )->pendingText.size() );
    m.pushText( ( "\n" + ggg::String( 100, 'y' ) + "\nshort\n" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( ( "[" + ggg::String( 100, 'y' ) + "][short]" ).c_str(), texts( m, "in" ).c_str() );
  }
  {
    StreamHostMachine m;   // S10 starts a new line before one gets too long
    const ggg::String x( 1500, 'x' ), y( 5000, 'y' ), q( "\"" ), next( "\",\"" );
    m.go( ( "S30 L\"s\" S8 T\"Text\"\nS20 R\"s\" V\"" + x + next + x + next + x + next + next + y + next + "z\"" ).c_str() );
    m.out.clear();
    m.go( "S10 R\"s\"" );
    const ggg::String line( "S20 R0 V\"" ), end( "\"\n" );
    TEST_ASSERT_TRUE( m.out == line + x + next + x + end + line + x + next + end + line + y + end + line + "z" + end + "OK\n" );
  }
  {
    StreamHostMachine m;   // a sink gives a line for each
    m.go( "S30 L\"o\" M\"out\" S4 T\"Text\"\nS20 R\"o\" V\"Lamp\",\"\",\"Fan\"" );
    std::vector<uint8_t> b;
    ggg::streamPull( &m, "out", b, 2 );
    TEST_ASSERT_EQUAL_STRING( "Lamp\n\n", std::string( b.begin(), b.end() ).c_str() );
    b = m.pull();
    TEST_ASSERT_EQUAL_STRING( "Fan\n", std::string( b.begin(), b.end() ).c_str() );
  }
  {
    StreamHostMachine m;   // texts take stream memory until they are drained
    m.go( "S30 L\"s\" M\"in\" S4 T\"Text\"" );
    const size_t empty = m.memory.used();
    m.go( "S20 R\"s\" V\"12345678\",\"\xC3\xA9\"" );
    TEST_ASSERT_EQUAL_INT( (int) empty + 10, (int) m.memory.used() );
    m.go( "S15 R\"s\" S1" );
    TEST_ASSERT_EQUAL_INT( (int) empty + 2, (int) m.memory.used() );
    m.limits.maxStreamMemory = (ggg::Index) empty + 5;
    m.go( "S20 R\"s\" V\"1234\"" );
    TEST_ASSERT_FALSE( m.pushText( "1234\n" ) );
    TEST_ASSERT_TRUE( m.pushText( "123\n" ) );
    TEST_ASSERT_EQUAL_STRING( "[\xC3\xA9][123]", texts( m, "in" ).c_str() );
    m.go( "S30 R\"s\"" );
    TEST_ASSERT_EQUAL_INT( (int) empty, (int) m.memory.used() );
    m.reset();
    TEST_ASSERT_EQUAL_INT( 0, (int) m.memory.used() );
  }
}

void test_stream_host_binding() {
  {
    StreamHostMachine m;   // a name holds one stream: binding again moves it
    m.go( "S30 L\"a\" M\"in\" S4\nS30 L\"b\" M\"in\" S4" );
    TEST_ASSERT_EQUAL_STRING( "b", ggg::boundStream( &m, "in" )->name.c_str() );
    TEST_ASSERT_TRUE( m.pushText( "1," ) );
    TEST_ASSERT_EQUAL_STRING( "OK\nS20 R1 V1\nOK\n", m.go( "S10 R\"a\"\nS10 R\"b\"" ).c_str() );
  }
  {
    StreamHostMachine m;   // S30 without M keeps the binding
    m.go( "S30 L\"s\" M\"in\" S4\nS30 L\"s\" S8" );
    TEST_ASSERT_EQUAL_INT( 8, (int) ggg::boundStream( &m, "in" )->capacity() );
  }
  {
    StreamHostMachine m;   // binding tells the host the kind; unknown names fail
    m.go( "S30 L\"o\" M\"out\" S4" );
    TEST_ASSERT_EQUAL_INT( 1, (int) m.binds.size() );
    TEST_ASSERT_EQUAL_STRING( "out:sink", m.binds[0].c_str() );
    TEST_ASSERT_EQUAL_STRING( "OK F12; no such host binding\n", m.go( "S30 L\"x\" M\"nope\"" ).c_str() );
  }
}

// Streams keep to the machine's memory and work, and a reset or the end of the
// machine lets them go.
void test_stream_limits() {
  const char *refused = "OK F9; out of memory\n";
  {
    StreamHostMachine m;
    m.limits.maxStreamMemory = 1200;
    TEST_ASSERT_EQUAL_STRING( "OK\n", m.go( "S30 L\"a\" S100" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( refused, m.go( "S30 L\"b\" S100" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( refused, m.go( "S30 L\"a\" S200" ).c_str() );   // old and new side by side
    TEST_ASSERT_EQUAL_STRING( "OK\n", m.go( "S30 L\"c\" T\"UNorm8\" S100" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "S-1; List streams\n; 0|\"a\": 0/100\n; 1|\"c\": 0/100\nOK\n", m.go( "S1" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "OK\n", m.go( "G30 L\"big\" S1000" ).c_str() );  // other pools are free
    const size_t used = m.memory.used( ggg::MemoryPool::Stream );
    for ( int i = 0; i < 20; i++ ) m.go( "S30 L\"a\" S5\nS20 R\"a\" V1,2\nS30 L\"a\" S100" );
    TEST_ASSERT_EQUAL_INT( (int) used, (int) m.memory.used( ggg::MemoryPool::Stream ) );
    // S20 keeps its values until the line ends, inside the memory left.
    m.limits.maxMemory = (ggg::Index) m.memory.used() + 1000;
    TEST_ASSERT_EQUAL_STRING( refused, m.go( "S20 R\"a\" V1:1000" ).c_str() );
  }
  {
    StreamHostMachine m;   // the host's offers stay, and can be bound again
    m.go( "S30 L\"s\" M\"in\" S8\nS30 L\"o\" M\"out\" S8\nS20 R\"s\" V1,2" );
    m.reset();
    TEST_ASSERT_EQUAL_INT( 0, (int) m.memory.used() );
    TEST_ASSERT_NULL( ggg::boundStream( &m, "in" ) );
    TEST_ASSERT_FALSE( m.pushText( "1," ) );
    TEST_ASSERT_EQUAL_INT( 0, (int) m.pull().size() );
    TEST_ASSERT_EQUAL_STRING( "S-1; List streams\nOK\n", m.go( "S1" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "OK\n", m.go( "S30 L\"t\" M\"in\" S4" ).c_str() );
    TEST_ASSERT_TRUE( m.pushText( "7," ) );
    assertStreamValues( { 7 }, m.values( "in" ), "bound after a reset" );
  }
  {
    StreamHostMachine m;   // copying a stream is work
    m.go( "G30 L\"w\" S200\nS30 L\"s\" S200\nS20 R\"s\" VK:200" );
    m.limits.maxWork = 100;
    for ( const char *line : { "S25 R\"s\" W\"w\"", "S10 R\"s\"", "S30 L\"t\" S200" } )
      TEST_ASSERT_EQUAL_STRING( "OK F9; too much work\n", m.go( line ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "S20 R0 V1,2\nOK\n", m.go( "S10 R\"s\" S2" ).c_str() );
  }
  {
    StreamHostMachine m;   // a name can't put a line of its own in the reply
    TEST_ASSERT_EQUAL_STRING( "OK\nS-1; List streams\n; 0|\"a\\nP10 V5\": 0/2\nOK\n",
      m.go( "S30 L\"a\\nP10 V5\" S2\nS1" ).c_str() );
  }
  // The end of a machine frees its streams.
  struct Counted : public ggg::Stream {
    int &count;
    Counted( int &c ) : count( c ) {}
    ~Counted() override { count++; }
  };
  int freed = 0;
  {
    StreamHostMachine m;
    m.streams->append( new Counted( freed ) );
  }
  TEST_ASSERT_EQUAL_INT( 1, freed );
}

void test_fixed_number_machine() {
  using Fixed = ggg::FixedTraits::Number;
  using Ops = ggg::NumberOps<Fixed>;

  TEST_ASSERT_EQUAL_INT32( 65536, Fixed( 1 ).raw() );
  TEST_ASSERT_EQUAL_INT32( 256, Fixed::fromRatio( 1, 256 ).raw() );
  TEST_ASSERT_EQUAL_INT32( 256, ( Fixed( 1 ) / Fixed( 256 ) ).raw() );
  TEST_ASSERT_EQUAL_INT32( 98304, Fixed::fromRatio( 3, 2 ).raw() );
  TEST_ASSERT_EQUAL_INT32(
    49152,
    ( Fixed::fromRatio( 3, 2 ) * Fixed::fromRatio( 1, 2 ) ).raw()
  );

  char *end = nullptr;
  Fixed parsed = Ops::parse( "-12.375e1x", &end );
  TEST_ASSERT_EQUAL_INT32( -8110080, parsed.raw() );
  TEST_ASSERT_EQUAL_CHAR( 'x', *end );
  TEST_ASSERT_EQUAL_STRING( "-123.75", Ops::format( parsed ).c_str() );

  Fixed unsupported;
  TEST_ASSERT_FALSE( ggg::applyOperator(
    "sinh", Fixed( 1 ), Fixed( 0 ), unsupported
  ) );

  FixedPrintMachine machine;
  machine.setup();
  machine.run( "P10 V1.5,-2.25,1:3\n" );
  TEST_ASSERT_EQUAL_STRING( "V1.5,-2.25,1,2,3\nOK\n", machine.out.c_str() );

  machine.out.clear();
  machine.run( "P10 V0H80\n" );
  TEST_ASSERT_EQUAL_STRING( "V0.5019683837890625\nOK\n", machine.out.c_str() );
}

// Matrix command layer: register table + G20 Write / G10 Read round-trip.
struct MatrixCmdMachine : public ggg::MachineT<ggg::FloatTraits> {
  std::string out;
  void write( const ggg::String &s ) override { out += s; }
};

// A host-locked matrix keeps its shape and storage: G30 may rename it, or
// restate its own shape, but any change fails with LimitExceeded. Asserted the
// same way in ts-test/ggggx.test.ts.
void test_matrix_locked() {
  MatrixCmdMachine m;
  m.addCommand( new ggg::MatrixInitT<ggg::FloatTraits>() );

  auto *strip = new ggg::Matrix<float,false,ggg::FloatTraits>( {3,8} );
  strip->allocate();
  strip->name = "strip";
  strip->locked = true;
  m.addRegister( strip );

  m.run( "G30 R\"strip\" S3,16\n" );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "F9; buffer is locked" ) );
  TEST_ASSERT_EQUAL_INT( 24, (int) strip->size );              // still 3x8

  m.out.clear();
  m.run( "G30 R\"strip\" T\"UNorm8\"\n" );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "F9; buffer is locked" ) );
  TEST_ASSERT_EQUAL_PTR( strip, m.getRegister( 0 ) );          // not replaced

  m.out.clear();
  m.run( "G30 R\"strip\" S3,8 L\"leds\"\n" );
  TEST_ASSERT_EQUAL_STRING( "OK\n", m.out.c_str() );
  TEST_ASSERT_EQUAL_STRING( "leds", strip->name.c_str() );

  ggg::DimType bigger = { 3, 16 };
  TEST_ASSERT_FALSE( strip->reshape( bigger ) );
}

// limits.maxMemory and the per-pool limits, and reset().
void test_memory_and_reset() {
  MatrixCmdMachine m;
  ggg::addConfiguredCommands<ggg::FloatTraits>( &m );
  auto ran = [&]( const char *program ) { m.out.clear(); m.run( program ); return m.out; };

  float cells[4] = { 1, 2, 3, 4 };
  auto *host = new ggg::Matrix<float,false,ggg::FloatTraits>( {4}, cells );
  host->name = "host";
  m.addRegister( host );
  auto *sized = new ggg::Matrix<float,false,ggg::FloatTraits>( {4} );
  sized->allocate();
  sized->name = "sized";
  m.addRegister( sized );

  m.limits.maxMatrixMemory = 2000;
  m.limits.maxProcedureMemory = 1200;
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( "G30 L\"a\" S200\n" ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "OK F9; out of memory\n", ran( "G30 L\"b\" S400\n" ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "OK F9; out of memory\n", ran( "G30 R\"a\" S400\n" ).c_str() );
  TEST_ASSERT_EQUAL_INT( 200, (int) m.getRegister( 2 )->size );

  // A body that doesn't fit is refused whole: none of its lines run.
  ggg::String body = "T10 L\"p\"\n";
  for ( int i = 0; i < 50; i++ ) body += "P10 V1\n";
  body += "T0\nP10 V2\n";
  TEST_ASSERT_EQUAL_STRING( "OK F9; out of memory\nV2\nOK\n", ran( body.c_str() ).c_str() );

  // A line past its length limit fails on its own; the next one runs.
  m.limits.maxLineLength = 40;
  ggg::String wide = "P10 V";
  for ( int i = 0; i < 50; i++ ) wide += "1,";
  // Values print as they arrive, so the start of the line is out by then.
  TEST_ASSERT_NOT_NULL( strstr( ran( ( wide + "\nP10 V3\n" ).c_str() ).c_str(), "\nOK F9; line too long\nV3\nOK\n" ) );

  // A program that renames, reshapes, defines, schedules, leaves a block open
  // and stops half way through a line.
  m.run( "G30 R\"host\" L\"gone\"\nG30 R\"sized\" S2,3\nT10 L\"q\"\nP10 V1\nT0\nT12 R\"q\" S0\nT10 L\"r\"\nP10 V\"" );
  m.reset();
  TEST_ASSERT_EQUAL_INT( 0, (int) m.memory.used() );
  TEST_ASSERT_EQUAL_INT( 2, (int) m.registers->count() );
  TEST_ASSERT_EQUAL_STRING( "host", host->name.c_str() );
  TEST_ASSERT_EQUAL_INT( 4, (int) sized->size );
  TEST_ASSERT_EQUAL_INT( 0, (int) m.poll( 0 ) );
  TEST_ASSERT_EQUAL_STRING( "V5\nOK\nOK\n", ran( "P10 V5\nT13\n" ).c_str() );
  // A name can't put a line of its own in the reply.
  TEST_ASSERT_EQUAL_STRING( "T-10 R0 L\"a\\nP10 V5\" S0\nOK\n", ran( "T10 L\"a\\nP10 V5\"\nT0\nT13\n" ).c_str() );

  // From inside write(), in the middle of an endless run.
  struct Stops : public ggg::RuntimeT<ggg::FloatTraits> {
    int writes = 0;
    void write( const ggg::String & ) override { if ( ++writes == 5 ) reset(); }
  } s;
  s.run( "T10 L\"p\"\nP10 V1\nT11 R\"p\"\nT0\nT11 R\"p\"\n" );
  TEST_ASSERT_EQUAL_INT( 0, (int) s.memory.used() );
  TEST_ASSERT_EQUAL_INT( 0, (int) s.procedures->count() );
  TEST_ASSERT_TRUE( s.writes < 12 );
}

// A host may delete its matrices before the machine or after it. Without a
// memory checker a stray read goes unseen, so the first pass keeps the matrix but
// marks it as program-made: a destructor that looks at it would release it.
// Text buffers beyond what cases/text.yaml covers: the host's side, memory,
// reset and long lines. Mirrors ts-test/TextMatrix.test.ts.
void test_matrix_text() {
  using Text = ggg::TextMatrixT<ggg::FloatTraits>;
  const auto quoted = []( const char *start, size_t length, const char *end = "\"\n" ) {
    return std::string( start ) + std::string( length, 'x' ) + end;
  };
  const char *refused = "OK F9; out of memory\n";

  // The host's own handle.
  Text names( { 2, 2 }, 4 );
  TEST_ASSERT_EQUAL_STRING( "Text(4)", names.storageName() );
  TEST_ASSERT_TRUE( names.writeText( "a", 0 ) );
  TEST_ASSERT_TRUE( names.writeText( "abcd", 3 ) );
  TEST_ASSERT_FALSE( names.writeText( "abcde", 3 ) );
  TEST_ASSERT_FALSE( names.writeText( "a", 4 ) );
  TEST_ASSERT_EQUAL_STRING( "abcd", names.readText( 3 )->c_str() );
  TEST_ASSERT_NULL( names.readText( 4 ) );
  TEST_ASSERT_EQUAL_INT( 5, (int) names.textBytes() );
  names.writeScalarFloat( 7, 0 );                              // no numbers here
  float number = -1;
  TEST_ASSERT_FALSE( names.readScalarChecked( 0, number ) );
  TEST_ASSERT_TRUE( names.reshape( { 1, 2 } ) );
  TEST_ASSERT_EQUAL_STRING( "a", names.readText( 0 )->c_str() );
  TEST_ASSERT_EQUAL_INT( 1, (int) names.textBytes() );

  MatrixCmdMachine m;
  ggg::addConfiguredCommands<ggg::FloatTraits>( &m );
  auto ran = [&]( const std::string &program ) { m.out.clear(); m.run( program ); return m.out; };

  // Text counts against the budget, and comes back.
  m.limits.maxMatrixMemory = 2000;
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( "G30 L\"a\" T\"Text\" S4\n" ).c_str() );
  const size_t empty = m.memory.used();
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( quoted( "G20 R\"a\" V\"", 1000 ) ).c_str() );
  TEST_ASSERT_EQUAL_INT( (int) empty + 1000, (int) m.memory.used() );
  TEST_ASSERT_EQUAL_STRING( refused, ran( quoted( "G20 R\"a\" P1 V\"", 1000 ) ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "", m.getRegister( 0 )->readText( 1 )->c_str() );
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( quoted( "G20 R\"a\" G1 V\"", 300 ) ).c_str() );
  TEST_ASSERT_EQUAL_INT( (int) empty + 1200, (int) m.memory.used() );
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( "G20 R\"a\" G1 V\"\"\n" ).c_str() );
  TEST_ASSERT_EQUAL_INT( (int) empty, (int) m.memory.used() );

  // G30 sees that V fits before it changes anything.
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( "G30 R\"a\" S2 V\"keep\",\"me\"\n" ).c_str() );
  const size_t held = m.memory.used();
  TEST_ASSERT_EQUAL_STRING( refused, ran( quoted( "G30 R\"a\" S8 G1 V\"", 250 ) ).c_str() );
  TEST_ASSERT_EQUAL_STRING( refused, ran( quoted( "G30 R\"a\" G1 V\"", 900 ) ).c_str() );
  TEST_ASSERT_EQUAL_STRING( refused, ran( quoted( "G30 L\"b\" T\"Text\" S8 G1 V\"", 250 ) ).c_str() );
  TEST_ASSERT_EQUAL_INT( 1, (int) m.registers->count() );
  TEST_ASSERT_EQUAL_INT( (int) held, (int) m.memory.used() );
  TEST_ASSERT_EQUAL_STRING( "G20 R0 P0 V\"keep\",\"me\"\nOK\n", ran( "G10 R0\n" ).c_str() );

  // A reshape or a new longest length moves the count with the text.
  TEST_ASSERT_EQUAL_STRING( "OK\nOK\n", ran( "G30 R\"a\" T\"Text(9)\"\nG30 R\"a\" S1\n" ).c_str() );
  TEST_ASSERT_EQUAL_INT( (int) ( held - 2 - sizeof( ggg::String ) ), (int) m.memory.used() );
  m.reset();
  TEST_ASSERT_EQUAL_INT( 0, (int) m.memory.used() );

  // Text a program puts in a host's matrix counts until reset, which leaves it
  // there and gives the matrix its shape back.
  auto *host = new Text( { 2 }, 400 );
  host->writeText( "host", 0 );
  host->name = "host";
  m.addRegister( host );
  m.limits.maxMatrixMemory = 500;
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( quoted( "G20 R\"host\" V\"", 400 ) ).c_str() );
  TEST_ASSERT_EQUAL_INT( 396, (int) m.memory.used() );
  TEST_ASSERT_EQUAL_STRING( refused, ran( quoted( "G20 R\"host\" P1 V\"", 400 ) ).c_str() );
  m.reset();
  TEST_ASSERT_EQUAL_INT( 0, (int) m.memory.used() );
  TEST_ASSERT_EQUAL_INT( 400, (int) host->readText( 0 )->size() );
  m.limits.maxMatrixMemory = 5000;
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( "G30 R\"host\" S2,2 V\"a\",\"b\",\"c\"\n" ).c_str() );
  m.reset();
  TEST_ASSERT_EQUAL_INT( 2, (int) host->size );
  TEST_ASSERT_EQUAL_STRING( "b", host->readText( 1 )->c_str() );
  TEST_ASSERT_EQUAL_INT( 0, (int) m.memory.used() );
  host->locked = true;
  TEST_ASSERT_EQUAL_STRING( "OK\n", ran( "G30 R\"host\" V\"c\"\n" ).c_str() );
  TEST_ASSERT_NOT_NULL( strstr( ran( "G30 R\"host\" S3\n" ).c_str(), "F9; buffer is locked" ) );
  TEST_ASSERT_NOT_NULL( strstr( ran( "G30 R\"host\" T\"Text\"\n" ).c_str(), "F9; buffer is locked" ) );

  // Long texts split over lines that replay; one past a line's share has a line
  // to itself.
  m.limits.maxMatrixMemory = 1 << 20;
  ran( quoted( "G30 L\"l\" T\"Text\" V\"a\",\"", 9000, "\",\"b\",\"c\"\n" ) );
  const std::string lines = ran( "G10 R\"l\"\n" );
  TEST_ASSERT_EQUAL_INT( 14 + 1 + 9013 + 1 + 18 + 1 + 3, (int) lines.size() );
  TEST_ASSERT_NOT_NULL( strstr( lines.c_str(), "\nG20 R1 P2 V\"b\",\"c\"\nOK\n" ) );
  const std::string copy = ran( "G30 L\"copy\" T\"Text\" S4\n" + lines + "G10 R1\n" );
  TEST_ASSERT_TRUE( copy.size() > lines.size() && copy.compare( copy.size() - lines.size(), lines.size(), lines ) == 0 );

  // Text costs work by its length.
  m.limits.maxWork = 1000;
  TEST_ASSERT_NOT_NULL( strstr( ran( "P13 A$l,$l,$l\n" ).c_str(), "F9; too much work" ) );
}

// A number with a set count of decimals, in every number type: the same text as
// JavaScript's toFixed.
template <class N> static void checkDecimals() {
  const auto text = []( N value, int decimals ) { return ggg::FormatNumber( value, decimals ); };
  const auto part = []( long over, long under ) { return ggg::NumberOps<N>::ratio( over, under ); };
  TEST_ASSERT_EQUAL_STRING( "0.13", text( part( 1, 8 ), 2 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "-0.13", text( part( -1, 8 ), 2 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "0.38", text( part( 3, 8 ), 2 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "0.375", text( part( 3, 8 ), 3 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "3", text( part( 5, 2 ), 0 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "10", text( part( 19, 2 ), 0 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "-100", text( part( -199, 2 ), 0 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "21.5", text( part( 257, 12 ) + part( 1, 24 ), 1 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "0.0", text( part( -1, 1000 ), 1 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "7.0000000000000000", text( N( 7 ), 16 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "\xE2\x88\x9E", text( ggg::NumberOps<N>::infinity(), 2 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "0.5", text( part( 1, 2 ), -1 ).c_str() );
}
void test_decimals() {
  checkDecimals<double>();
  checkDecimals<float>();
  checkDecimals<ggg::FixedTraits::Number>();
  TEST_ASSERT_EQUAL_STRING( "1.00", ggg::FormatNumber( 1.005, 2 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "1e+21", ggg::FormatNumber( 1e21, 2 ).c_str() );
  TEST_ASSERT_EQUAL_STRING( "\xE2\x88\x85", ggg::FormatNumber( (double) NAN, 2 ).c_str() );
}

// Text commands beyond what cases/gggax.yaml covers: limits, memory, a host's
// own buffers, and bytes that aren't UTF-8. Mirrors ts-test/gggax.test.ts.
void test_text_commands() {
  const auto x = []( size_t length ) { return std::string( length, 'x' ); };
  const char *noMemory = "OK F9; out of memory\n", *noWork = "OK F9; too much work\n";
  const auto machine = []() {
    auto m = std::make_unique<MatrixCmdMachine>();
    ggg::addConfiguredCommands<ggg::FloatTraits>( m.get() );
    return m;
  };
  const auto ran = []( MatrixCmdMachine &m, const std::string &program ) { m.out.clear(); m.run( program + "\n" ); return m.out; };
  const auto text = []( MatrixCmdMachine &m, const char *name, int cell ) { return *m.resolveRegisterByName( name )->readText( cell ); };

  {   // New text counts against the budget, and too much of it changes nothing.
    auto held = machine();
    MatrixCmdMachine &m = *held;
    m.limits.maxMatrixMemory = 2000;
    ran( m, "G30 L\"a\" T\"Text\" S3 V\"" + x( 500 ) + "\",\"b\",\"c\"" );
    const size_t used = m.memory.used();
    TEST_ASSERT_EQUAL_STRING( "OK\n", ran( m, "A40 W\"a\" P1 V$a[0],$a[0]" ).c_str() );
    TEST_ASSERT_EQUAL_INT( (int) used + 999, (int) m.memory.used() );
    TEST_ASSERT_EQUAL_STRING( noMemory, ran( m, "A42 W\"a\" V\"x\",$a[1],$a[1]" ).c_str() );
    TEST_ASSERT_EQUAL_INT( 500, (int) text( m, "a", 0 ).size() );
    TEST_ASSERT_EQUAL_INT( 1000, (int) text( m, "a", 1 ).size() );
    TEST_ASSERT_EQUAL_STRING( "c", text( m, "a", 2 ).c_str() );
    TEST_ASSERT_EQUAL_INT( (int) used + 999, (int) m.memory.used() );
    TEST_ASSERT_EQUAL_STRING( "OK\n", ran( m, "A41 W\"a\"" ).c_str() );
    TEST_ASSERT_EQUAL_INT( (int) used - 502, (int) m.memory.used() );
  }
  {   // A big size is refused before anything is built.
    auto held = machine();
    MatrixCmdMachine &m = *held;
    ran( m, "G30 L\"a\" T\"Text\" V\"keep\"" );
    TEST_ASSERT_EQUAL_STRING( noWork, ran( m, "A42 W\"a\" V\"x\" S1000000000 T\"left\"" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( noWork, ran( m, "A42 W\"a\" V\"x\" S1e30 T\"right\" B\"\xE2\x98\x83\"" ).c_str() );
    m.limits.maxWork = 0;                          // then its memory is what counts
    TEST_ASSERT_EQUAL_STRING( noMemory, ran( m, "A42 W\"a\" V\"x\" S1e30 T\"right\" B\"\xE2\x98\x83\"" ).c_str() );
    m.limits.maxMemory = 100000;
    TEST_ASSERT_EQUAL_STRING( noMemory, ran( m, "A42 W\"a\" V\"x\" S1000000 T\"left\"" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( noMemory, ran( m, "A40 W\"a\" V0:200 B\"" + x( 1000 ) + "\"" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "keep", text( m, "a", 0 ).c_str() );
  }
  {   // Searching and comparing cost work by the characters looked at.
    auto held = machine();
    MatrixCmdMachine &m = *held;
    m.limits.maxWork = 20000;
    ran( m, "G30 L\"a\" T\"Text\" S2 V\"" + x( 4000 ) + "\"" );
    ran( m, "G30 L\"b\" T\"Text\" S2 V\"" + x( 400 ) + "y\"" );
    TEST_ASSERT_EQUAL_STRING( noWork, ran( m, "A41 W\"a\" V$a[0] B$b[0]" ).c_str() );
    TEST_ASSERT_EQUAL_INT( 4000, (int) text( m, "a", 0 ).size() );
    ran( m, "G30 L\"n\" S200\nG30 L\"many\" T\"Text\" S200 G1 V\"x\",\"y\"\nG30 L\"all\" T\"Text\" S201 G1 V\"z\"" );
    TEST_ASSERT_EQUAL_STRING( "OK\n", ran( m, "A46 W\"n\" V$many B$many" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( noWork, ran( m, "A46 W\"n\" V$many B$all N7" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "G20 R2 P0 V0,1\nOK\n", ran( m, "G10 R\"n\" S2" ).c_str() );
  }
  {   // A locked buffer takes answers, and a watcher sees them.
    auto held = machine();
    MatrixCmdMachine &m = *held;
    auto *host = new ggg::TextMatrixT<ggg::FloatTraits>( { 2 }, 8 );
    host->writeText( "a", 0 );
    host->writeText( "b", 1 );
    host->name = "host";
    host->locked = true;
    m.addRegister( host );
    ran( m, "G25 R\"host\"" );
    TEST_ASSERT_EQUAL_STRING( "OK\n", ran( m, "A42 W\"host\" V\"a\",\"new\"" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "G20 R0 P1 V\"new\"\nOK\n", ran( m, "G25 R\"host\"" ).c_str() );
  }
  {   // A byte that isn't part of a whole character is one by itself.
    auto held = machine();
    MatrixCmdMachine &m = *held;
    auto *host = new ggg::TextMatrixT<ggg::FloatTraits>( { 1 } );
    host->writeText( "\xFF" "a\xE2\x98" "b\xC3", 0 );
    host->name = "raw";
    m.addRegister( host );
    ran( m, "G30 L\"n\" S1\nG30 L\"c\" T\"Text\" S7" );
    TEST_ASSERT_EQUAL_STRING( "OK\n", ran( m, "A48 W\"n\" V$raw" ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "G20 R1 P0 V6\nOK\n", ran( m, "G10 R\"n\"" ).c_str() );
    ran( m, "A41 W\"c\" V$raw B\"\"" );
    TEST_ASSERT_EQUAL_STRING( "\xE2", text( m, "c", 2 ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "\xC3", text( m, "c", 5 ).c_str() );
    TEST_ASSERT_EQUAL_STRING( "", text( m, "c", 6 ).c_str() );
  }
}
void test_matrix_lifetime() {
  using Host = ggg::Matrix<float,false,ggg::FloatTraits>;
  struct Counted : public Host {
    int &released;
    Counted( int &count ) : Host( {4} ), released( count ) {}
    void release() override { released++; Host::release(); }
  };
  // Programs that rename and resize a host's matrix, watch it, and make, replace
  // and iterate over buffers of their own.
  const char *program = "G30 R\"host\" S2,3 L\"new\"\nG25 R\"new\"\n"
    "G30 L\"a\" S4 V1,2\nG30 R\"a\" T\"UNorm8\"\nT9 V1,2 R\"it\"\nP10 V$it\nT0\nT10 L\"open\"\n";
  int released = 0;
  for ( bool marked : { true, false } ) {
    auto *m = new MatrixCmdMachine();
    ggg::addConfiguredCommands<ggg::FloatTraits>( m );
    auto *host = new Counted( released );
    host->allocate();
    host->name = "host";
    m->addRegister( host );
    m->run( program );
    TEST_ASSERT_NULL( strstr( m->out.c_str(), "F" ) );
    TEST_ASSERT_EQUAL_INT( 6, (int) host->size );
    TEST_ASSERT_EQUAL_INT( 3, (int) m->registers->count() );
    host->machineCreated = marked;
    delete m;
    TEST_ASSERT_EQUAL_INT( 0, released );
    delete host;                         // gives its memory back to no machine
  }

  // Really gone, for a run under a memory checker.
  auto *m = new MatrixCmdMachine();
  ggg::addConfiguredCommands<ggg::FloatTraits>( m );
  auto *host = new Host( {4} );
  host->allocate();
  host->name = "host";
  m->addRegister( host );
  m->run( program );
  delete host;
  delete m;
}

// limits.maxWork, shouldStop(), and a reset from the middle of a command.
void test_work() {
  struct Host : public ggg::RuntimeT<ggg::FloatTraits> {
    std::string out;
    int asked = 0, resetAt = 0;
    bool stop = false;
    void write( const ggg::String &s ) override { out += s; }
    bool shouldStop() override {
      if ( ++asked == resetAt ) reset();
      return stop;
    }
    std::string ran( const char *program ) { out.clear(); run( program ); return out; }
  } m;
  const char *big = "G30 L\"k\" S20,20 V1 G1\nG30 L\"a\" S30,30 V1 G1\nG30 L\"d\" S30,30\n";
  const char *convolve = "G41 R\"a\" W\"d\" M\"k\"\n";
  const char *costly[] = {
    convolve,
    "G30 L\"s\" S2,2,2,2,2\nG30 L\"e\" S1,1,1,1,2\nG40 R\"s\" W\"e\" M0,9,0,9,0,9,0,9,0,9 F\"mean\"\n",
    "G20 R\"a\" P-2000000000 G1 V1\n",
    "T9 V1:100\nG10 R\"a\"\nT0\n",
    "T10 L\"q\"\nP10 V0:900\nT11 R\"q\"\nT0\nT11 R\"q\"\n",
  };
  m.limits.maxWork = 20000;
  for ( const char *program : costly ) {
    m.reset();
    m.run( big );
    const std::string out = m.ran( program );
    const size_t at = out.find( "OK F9; too much work\n" );
    TEST_ASSERT_TRUE( at != std::string::npos );
    TEST_ASSERT_EQUAL_INT( (int) out.size(), (int) at + 21 );    // last, and once
    TEST_ASSERT_EQUAL_STRING( "V1\nOK\n", m.ran( "P10 V1\n" ).c_str() );
  }

  m.reset();
  m.limits.maxWork = 0;
  m.run( big );
  m.stop = true;
  TEST_ASSERT_EQUAL_STRING( "OK F9; stopped by the host\n", m.ran( convolve ).c_str() );
  m.stop = false;
  TEST_ASSERT_EQUAL_STRING( "OK\n", m.ran( convolve ).c_str() );
  m.asked = 0;
  m.resetAt = 3;
  TEST_ASSERT_EQUAL_STRING( "", m.ran( convolve ).c_str() );
  TEST_ASSERT_EQUAL_INT( 3, m.asked );
  TEST_ASSERT_EQUAL_INT( 0, (int) m.registers->count() );
  TEST_ASSERT_EQUAL_STRING( "V2\nOK\n", m.ran( "P10 V2\n" ).c_str() );
}

// Fixed point reads a byte back as the byte that was written, and what it (or a
// float) prints lands on the same step again.
template <class T>
void storedBytesSurvive( const char *storage ) {
  struct Host : public ggg::RuntimeT<T> {
    std::string out;
    void write( const ggg::String &s ) override { out += s; }
    std::string ran( const std::string &p ) { out.clear(); this->run( p ); return out; }
  } m;
  m.ran( std::string( "G30 L\"a\" S256 T\"" ) + storage + "\" V0G00:255\nG30 L\"b\" S256 T\"" + storage + "\"\n" );
  m.ran( "G20 R\"a\" V0:1/256\n" );
  const std::string first = m.ran( "G10 R\"a\"\n" );
  std::string copy = first;
  for ( size_t at = 0; ( at = copy.find( "G20 R0", at ) ) != std::string::npos; at += 6 ) copy[at + 5] = '1';
  m.ran( copy );
  const std::string second = m.ran( "G10 R\"b\"\n" );
  TEST_ASSERT_EQUAL_STRING( copy.c_str(), second.c_str() );
}
void test_stored_values_survive() {
  for ( const char *storage : { "UNorm8", "Norm8", "UNorm4", "Norm4" } ) {
    storedBytesSurvive<ggg::FixedTraits>( storage );
    storedBytesSurvive<ggg::FloatTraits>( storage );
    storedBytesSurvive<ggg::DoubleTraits>( storage );
  }
  storedBytesSurvive<ggg::FloatTraits>( "Norm16" );
}

void test_matrix_commands() {
  MatrixCmdMachine m;
  m.addCommand( new ggg::MatrixWriteT<ggg::FloatTraits>() );
  m.addCommand( new ggg::MatrixReadT<ggg::FloatTraits>() );

  auto mat = new ggg::Matrix<float,true,ggg::FloatTraits>({1,4});  // 1 comp x 4 = size 4, watched
  mat->allocate();
  mat->name = "buf0";
  m.addRegister( mat );

  TEST_ASSERT_EQUAL_PTR( mat, m.getRegister(0) );

  m.run("G20 R0 P0 V10,20,30,40\n");
  TEST_ASSERT_EQUAL_FLOAT( 10, mat->readNumber(0) );
  TEST_ASSERT_EQUAL_FLOAT( 40, mat->readNumber(3) );
  TEST_ASSERT_TRUE( mat->changeIndex > 0 );
  TEST_ASSERT_EQUAL_STRING( "OK\n", m.out.c_str() );

  m.out.clear();
  m.run("G20 R0 P1 V99\n");                 // partial write at offset
  TEST_ASSERT_EQUAL_FLOAT( 99, mat->readNumber(1) );
  TEST_ASSERT_EQUAL_FLOAT( 10, mat->readNumber(0) );

  m.out.clear();
  m.run("G10 R0 P0 S4\n");                   // read -> replayable G20 write
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "G20 R0 P0 V10,99,30,40" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "OK\n" ) );

  m.out.clear();
  m.run("G10 R0 P0,2 S1,2\n");               // sub-box read: P/S are component-first
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "G20 R0 P0,2 V30,40" ) );

  // Address the same register by name (L) instead of index (R).
  m.out.clear();
  m.run("G20 R\"buf0\" P0 V7,8\n");
  TEST_ASSERT_EQUAL_FLOAT( 7, mat->readNumber(0) );
  TEST_ASSERT_EQUAL_FLOAT( 8, mat->readNumber(1) );
  TEST_ASSERT_EQUAL_STRING( "OK\n", m.out.c_str() );

  m.out.clear();
  m.run("G10 R\"buf0\" P0 S2\n");            // read by name -> replayable G20 (by index)
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "G20 R0 P0 V7,8" ) );

  // R is the universal selector: a string R resolves by name, just like L.
  m.out.clear();
  m.run("G20 R\"buf0\" P0 V3,4\n");
  TEST_ASSERT_EQUAL_FLOAT( 3, mat->readNumber(0) );
  TEST_ASSERT_EQUAL_FLOAT( 4, mat->readNumber(1) );
  TEST_ASSERT_EQUAL_STRING( "OK\n", m.out.c_str() );

  m.out.clear();
  m.run("G10 R\"buf0\" P0 S2\n");            // read by name via R -> replayable G20 (by index)
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "G20 R0 P0 V3,4" ) );

  // Q write operators: combine the incoming value with the current cell.
  mat->writeScalarFloat( 10, 0 );
  mat->writeScalarFloat( 20, 1 );
  m.run("G20 R0 P0 Q\"add\" V5,5\n");        // add: 10+5, 20+5
  TEST_ASSERT_EQUAL_FLOAT( 15, mat->readNumber(0) );
  TEST_ASSERT_EQUAL_FLOAT( 25, mat->readNumber(1) );
  m.run("G20 R0 P0 Q\"mult\" V2,2\n");       // mult: 15*2, 25*2
  TEST_ASSERT_EQUAL_FLOAT( 30, mat->readNumber(0) );
  TEST_ASSERT_EQUAL_FLOAT( 50, mat->readNumber(1) );
  m.run("G20 R0 P0 Q\"neg\" V0\n");          // unary neg (V0 guard): -30
  TEST_ASSERT_EQUAL_FLOAT( -30, mat->readNumber(0) );

  delete mat;
}

// Self-documentation: D2, D4, D5, and D6 stream their individual sections; D1
// streams all four, including result schemas, live references, and controls.
void test_doc_commands() {
  MatrixCmdMachine m;
  auto *matrixRead = new ggg::MatrixReadT<ggg::FloatTraits>();
  matrixRead->addExample( "R0 S1", "Read one scalar." );
  matrixRead->addControl( R"({"test":true,"nested":{"value":2}})" );
  m.addCommand( matrixRead );
  m.addCommand( new ggg::MatrixBlitT<ggg::FloatTraits>() );
  m.addCommand( new ggg::LanguageDescriptionT<ggg::FloatTraits>() );
  m.addCommand( new ggg::LanguageBasicsT<ggg::FloatTraits>() );
  m.addCommand( new ggg::CommandsListT<ggg::FloatTraits>() );
  m.addCommand( new ggg::EnumsListT<ggg::FloatTraits>() );
  m.addCommand( new ggg::ControlsListT<ggg::FloatTraits>() );
  auto *reg = new ggg::Matrix<float,false,ggg::FloatTraits>( {1} );
  reg->allocate();
  reg->name = "r";
  m.addRegister( reg );

  m.run( "D2\n" );
  TEST_ASSERT_NULL( strstr( m.out.c_str(), "\n;" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-20 L\"argument.form\" T\"form\" V\"glyph+data\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-20 L\"list.grouping\" T\"constraint\" V\"no-parentheses\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-21 T\"valid\" V\"G20 R0 P0,0 Q1 V1,0.5 ; trailing comment\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-21 T\"invalid\" V\"G20 R0 P(0,0) V1\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-21 T\"invalid\" V\"# comment\"" ) );

  m.out.clear();
  m.run( "D4\n" );
  TEST_ASSERT_NULL( strstr( m.out.c_str(), "\n;" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-41 B\"G40\" U\"R\" T\"reference\" R\"ggggx.register\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-41 B\"G40\" U\"T\" T\"enum\" R\"ggggx.transform\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-40 B\"G40\" T\"command\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-40 B\"D2\" T\"command\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-40 B\"D-20\" T\"result\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-40 B\"D-21\" T\"result\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-40 B\"D-40\" T\"result\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D-40\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D-41\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D-42\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D-45\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D-50\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D-51\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D6\" T\"command\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D-60\" T\"result\" S1" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-41 B\"D-42\" U\"W\" T\"string\" A\"Returned command code.\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-42 B\"G10\" W\"G20\" A\"Replayable buffer write.\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-41 B\"D-45\" U\"V\" T\"string\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-45 B\"G10\" V\"R0 S1\" A\"Read one scalar.\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-41 B\"D-60\" U\"V\" T\"string\" M\"json-object\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-42 B\"D1\" W\"D-42\" A\"Command-to-command return relation.\"" ) );
  TEST_ASSERT_NULL( strstr( m.out.c_str(), "\nD-50 " ) );

  m.out.clear();
  m.run( "D6\n" );
  TEST_ASSERT_EQUAL_STRING(
    "D-60 V`{\"test\":true,\"nested\":{\"value\":2}}\nOK\n",
    m.out.c_str()
  );

  m.out.clear();
  m.run( "D5\n" );
  TEST_ASSERT_NULL( strstr( m.out.c_str(), "\n;" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R1 V-40 L\"command\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R1 V-41 L\"argument\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R1 V-42 L\"return\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R1 V-45 L\"example\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R2 V-50 L\"group\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R2 V-51 L\"entry\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R7 V-20 L\"rule\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R7 V-21 L\"example\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R8 V3 L\"control\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R9 V1 L\"invalid\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-50 R17 L\"ControlResultRecord\" S1 T\"enum\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R17 V-60 L\"description\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-50 R13 L\"ggggx.operator\" S58 T\"enum\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R13 V2 L\"add\" A\"Add: current + incoming.\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R13 V44 L\"hypot\" A\"Euclidean norm of current and incoming.\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R13 V57 L\"atanh\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-50 R14 L\"ggggx.transform\" S4 T\"enum\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R14 V3 L\"offset\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-50 R10 L\"ggggx.register\" S1 T\"reference\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-51 R10 V0 L\"r\"" ) );

  m.out.clear();
  m.run( "D1\n" );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-20 L\"argument.form\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(), "D-40 B\"D4\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-50 R1 L\"CommandResultRecord\"" ) );
  TEST_ASSERT_NOT_NULL( strstr( m.out.c_str(),
    "D-60 V`{\"test\":true,\"nested\":{\"value\":2}}" ) );
}

// Quoted-string arguments: an L"..." token (a quoted string under a code) must
// reach hookString() with the buffered text, and following args must still
// parse. Guards the parser fix in Machine.h (dataAppend(String) delivering the
// value + quote-mode exit so trailing args parse).
struct StringArgCmd : public ggg::CommandTypeT<ggg::FloatTraits> {
  std::string gotName;
  std::vector<float> vals;
  StringArgCmd() { name = "U20"; }
  void hookCommand() override { gotName.clear(); vals.clear(); }
  void hookString() override { gotName = string; }
  void hookNumber() override { if ( code == 'V' ) vals.push_back( (float) number ); }
};

struct StringArgMachine : public ggg::MachineT<ggg::FloatTraits> {
  std::string out;
  StringArgCmd cmd;
  void write( const ggg::String &s ) override { out += s; }
  void setup() override { addCommand( &cmd ); }
};

void test_string_arg() {
  StringArgMachine m;
  m.setup();

  m.run( "U20 L\"brightness\" V0.8\n" );        // L name first, then value
  TEST_ASSERT_EQUAL_STRING( "brightness", m.cmd.gotName.c_str() );
  TEST_ASSERT_EQUAL_INT( 1, (int) m.cmd.vals.size() );
  TEST_ASSERT_EQUAL_FLOAT( 0.8, m.cmd.vals[0] );

  m.run( "U20 V1,0,0.5 L\"color\"\n" );          // values first, L name last
  TEST_ASSERT_EQUAL_STRING( "color", m.cmd.gotName.c_str() );
  TEST_ASSERT_EQUAL_INT( 3, (int) m.cmd.vals.size() );
  TEST_ASSERT_EQUAL_FLOAT( 0.5, m.cmd.vals[2] );

  m.run( "U20 L\"only\"\n" );                     // name only, no values
  TEST_ASSERT_EQUAL_STRING( "only", m.cmd.gotName.c_str() );
  TEST_ASSERT_EQUAL_INT( 0, (int) m.cmd.vals.size() );
}

// Flow control: procedures via the command gate (T10 define / T0 end / T11 run).
struct FlowMachine : public ggg::MachineT<ggg::FloatTraits> {
  std::string out;
  void write( const ggg::String &s ) override { out += s; }
  void setup() override {
    addCommand( new ggg::PrintNumbersT<ggg::FloatTraits>() );
    addCommand( new ggg::ProcedureInitT<ggg::FloatTraits>() );
    addCommand( new ggg::BlockEndT<ggg::FloatTraits>() );
    addCommand( new ggg::ProcedureRunT<ggg::FloatTraits>() );
    addCommand( new ggg::ConditionalT<ggg::FloatTraits>() );
    addCommand( new ggg::LabelT<ggg::FloatTraits>() );
    addCommand( new ggg::JumpT<ggg::FloatTraits>() );
  }
};

void test_flow_procedures() {
  // Defining a procedure does not execute its body.
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"p\"\nP10 V42\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "", m.out.c_str() );
    ggg::TProcedure *p = m.getProcedure( "p", false );
    TEST_ASSERT_NOT_NULL( p );
    TEST_ASSERT_EQUAL_INT( 1, (int) p->lines.size() );
    TEST_ASSERT_EQUAL_STRING( "P10 V42", p->lines[0].c_str() );
  }

  // Running a procedure executes its body in order.
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"p\"\nP10 V1\nP10 V2\nT0\nT11 R\"p\"\n" );
    TEST_ASSERT_EQUAL_STRING( "V1\nOK\nV2\nOK\n", m.out.c_str() );
  }

  // A procedure that runs ITSELF must terminate at the queue bound. drainPending
  // pops as it goes, so pending.size() stays small and the enqueueLines guard
  // never fires -- without the total-work bound in drainPending this spins
  // forever, which on embedded means until reset. If this regresses the suite
  // HANGS rather than failing, so treat a timeout here as this bug.
  // The exact output is asserted identically in ts-test/gggtxFlow.test.ts: the
  // two engines must spend the budget at the SAME point, which is only true
  // because both count machine-enqueued work and ignore host input.
  {
    FlowMachine m; m.setup();
    m.limits.maxQueue = 10;
    m.run( "T10 L\"boom\"\nP10 V1\nT11 R\"boom\"\nT0\nT11 R\"boom\"\n" );
    TEST_ASSERT_EQUAL_STRING(
      "V1\nOK\nV1\nOK\nV1\nOK\nV1\nOK\nV1\nOK\nOK F2\n", m.out.c_str() );
  }

  // Redefining a procedure overwrites the previous body.
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"p\"\nP10 V1\nT0\nT10 L\"p\"\nP10 V2\nT0\nT11 R\"p\"\n" );
    TEST_ASSERT_EQUAL_STRING( "V2\nOK\n", m.out.c_str() );
  }

  // Running an unknown procedure reports failure (OK id + F6 = ProcedureNotFound).
  {
    FlowMachine m; m.setup();
    m.run( "T11 R\"nope\"\n" );
    TEST_ASSERT_EQUAL_STRING( "OK F6\n", m.out.c_str() );
  }

  // Nested definition is captured as source; inner defined only when outer runs.
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"outer\"\nT10 L\"inner\"\nP10 V7\nT0\nT0\n" );
    TEST_ASSERT_NULL( m.getProcedure( "inner", false ) );  // not defined yet
    m.run( "T11 R\"outer\"\n" );                            // defines inner
    TEST_ASSERT_EQUAL_STRING( "", m.out.c_str() );
    TEST_ASSERT_NOT_NULL( m.getProcedure( "inner", false ) );
    m.run( "T11 R\"inner\"\n" );                            // now runs inner
    TEST_ASSERT_EQUAL_STRING( "V7\nOK\n", m.out.c_str() );
  }

  // A procedure can call another procedure (ordering via front-insert).
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"a\"\nP10 V1\nT0\nT10 L\"b\"\nT11 R\"a\"\nP10 V2\nT0\nT11 R\"b\"\n" );
    TEST_ASSERT_EQUAL_STRING( "V1\nOK\nV2\nOK\n", m.out.c_str() );
  }
}

// References: a bare $name reads the whole register; unknown -> no values.
struct RefMachine : public ggg::MachineT<ggg::FloatTraits> {
  std::string out;
  void write( const ggg::String &s ) override { out += s; }
  void setup() override { addCommand( new ggg::PrintNumbersT<ggg::FloatTraits>() ); }
};

void test_references() {
  RefMachine m; m.setup();
  auto mat = new ggg::Matrix<float,false,ggg::FloatTraits>( {1,3} );   // 1 component x 3 = size 3
  mat->allocate();
  mat->name = "r";
  mat->writeScalarFloat( 10, 0 );
  mat->writeScalarFloat( 20, 1 );
  mat->writeScalarFloat( 30, 2 );
  m.addRegister( mat );

  m.run( "P10 V$r\n" );                       // bare ref -> whole register
  TEST_ASSERT_EQUAL_STRING( "V10,20,30\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r W$r\n" );                   // ref mid-line, then another
  TEST_ASSERT_EQUAL_STRING( "V10,20,30 W10,20,30\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$x\n" );                       // unknown register -> no values
  TEST_ASSERT_EQUAL_STRING( "\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[1]\n" );                     // single subscript -> one scalar
  TEST_ASSERT_EQUAL_STRING( "V20\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[0:2]\n" );                   // range subscript (inclusive)
  TEST_ASSERT_EQUAL_STRING( "V10,20,30\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[0,2]\n" );                   // comma list of indices
  TEST_ASSERT_EQUAL_STRING( "V10,30\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[5]\n" );                     // out-of-range index -> dropped
  TEST_ASSERT_EQUAL_STRING( "\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[1:]\n" );                     // open range -> runs to the register's end
  TEST_ASSERT_EQUAL_STRING( "V20,30\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[1>]\n" );                     // ">" is the exclusive spelling, same values
  TEST_ASSERT_EQUAL_STRING( "V20,30\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[0:]\n" );                     // open from 0 -> the whole register
  TEST_ASSERT_EQUAL_STRING( "V10,20,30\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[0:1|0:1]\n" );                // coordinates; r's second axis is 1 wide
  TEST_ASSERT_EQUAL_STRING( "V10,20\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V$r[1|1]\n" );                     // (1,1) is outside a 1-D register
  TEST_ASSERT_EQUAL_STRING( "\nOK\n", m.out.c_str() );

  delete mat;
}

// T20/T21 jumps. The language cases live in the corpus (cases/flow.yaml
// jump_*); these pin the work budget, asserted identically in
// ts-test/gggtxFlow.test.ts.
void test_flow_jumps() {
  // An endless jump loop terminates at the work budget.
  {
    FlowMachine m; m.setup();
    m.limits.maxQueue = 10;
    m.run( "T9 A1\nT20 L\"a\"\nP10 V1\nT21 R\"a\"\nT0\n" );
    TEST_ASSERT_EQUAL_STRING(
      "V1\nOK\nV1\nOK\nV1\nOK\nV1\nOK\nV1\nOK\nOK F2\n", m.out.c_str() );
  }

  // Lines passed over on the way to a label cost nothing: the 15 lines before
  // the jump run once (15 of the budget); replayed and passed over, they would
  // cost 32 more and trip a budget of 40.
  {
    FlowMachine m; m.setup();
    m.limits.maxQueue = 40;
    std::string program = "T9 A1\n";
    for ( int i = 0; i < 15; i++ ) program += "P10 V9\n";
    program += "T21 R\"end\"\n";
    for ( int i = 0; i < 15; i++ ) program += "P10 V8\n";
    program += "T20 L\"end\"\nP10 V2\nT0\n";
    m.run( program );
    std::string expected;
    for ( int i = 0; i < 15; i++ ) expected += "V9\nOK\n";
    expected += "V2\nOK\n";
    TEST_ASSERT_EQUAL_STRING( expected.c_str(), m.out.c_str() );
  }

  // A jump in a procedure leaves the caller's remaining lines alone.
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"p\"\nT21 R\"end\"\nP10 V1\nT20 L\"end\"\nT0\n"
           "T9 A1\nT11 R\"p\"\nP10 V2\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "V2\nOK\n", m.out.c_str() );
  }

  // A label that never comes ends the seek at the block's end with F10, and
  // the machine carries on.
  {
    FlowMachine m; m.setup();
    m.run( "T9 A1\nT21 R\"nope\"\nP10 V1\nT0\nP10 V2\n" );
    TEST_ASSERT_EQUAL_STRING( "OK F10\nV2\nOK\n", m.out.c_str() );
  }

  // A procedure redefined while it runs keeps jumping in the body it started
  // with: the block owns its lines.
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"p\"\nT9 A1\nT10 L\"p\"\nP10 V9\nT0\nT0\n"
           "T21 R\"end\"\nP10 V1\nT20 L\"end\"\nP10 V2\nT0\nT11 R\"p\"\n" );
    TEST_ASSERT_EQUAL_STRING( "V2\nOK\n", m.out.c_str() );
  }
}

// Flow control: T9 one-shot conditionals (A=all truthy, O=any truthy).
void test_flow_conditionals() {
  // A1 runs; A0 skips.
  {
    FlowMachine m; m.setup();
    m.run( "T9 A1\nP10 V42\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "V42\nOK\n", m.out.c_str() );
  }
  {
    FlowMachine m; m.setup();
    m.run( "T9 A0\nP10 V42\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "", m.out.c_str() );
  }
  // A requires all truthy; Y requires any truthy.
  {
    FlowMachine m; m.setup();
    m.run( "T9 A1,0\nP10 V42\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "", m.out.c_str() );
  }
  {
    FlowMachine m; m.setup();
    m.run( "T9 Y0,0,1\nP10 V42\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "V42\nOK\n", m.out.c_str() );
  }
  // A skipped conditional swallows a nested block; execution resumes after.
  {
    FlowMachine m; m.setup();
    m.run( "T9 A0\nT9 A1\nP10 V1\nT0\nT0\nP10 V2\n" );
    TEST_ASSERT_EQUAL_STRING( "V2\nOK\n", m.out.c_str() );
  }
  // A true conditional runs a nested conditional.
  {
    FlowMachine m; m.setup();
    m.run( "T9 A1\nT9 A1\nP10 V1\nT0\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "V1\nOK\n", m.out.c_str() );
  }
  // A procedure body may contain conditionals.
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"p\"\nT9 A1\nP10 V1\nT0\nT9 A0\nP10 V2\nT0\nT0\nT11 R\"p\"\n" );
    TEST_ASSERT_EQUAL_STRING( "V1\nOK\n", m.out.c_str() );
  }
}

// Flow control: T9 V per-value iteration with a name/index iteration register.
// The register name is given as a string under code R (R"it"), matching TS.
void test_flow_iteration() {
  // Iterate explicit values, exposing the value as $it.
  {
    FlowMachine m; m.setup();
    m.run( "T9 V10,20,30 R\"it\"\nP10 V$it\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "V10\nOK\nV20\nOK\nV30\nOK\n", m.out.c_str() );
  }
  // Iterate a range.
  {
    FlowMachine m; m.setup();
    m.run( "T9 V0:3 R\"it\"\nP10 V$it\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "V0\nOK\nV1\nOK\nV2\nOK\nV3\nOK\n", m.out.c_str() );
  }
  // Iteration register addressable by index (R0 -> read $0).
  {
    FlowMachine m; m.setup();
    m.run( "T9 V7,8 R0\nP10 V$0\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "V7\nOK\nV8\nOK\n", m.out.c_str() );
  }
  // P selects a scalar offset; an on-demand register grows through that cell.
  {
    FlowMachine m; m.setup();
    m.run( "T9 V7,8 R\"it\" P2\nP10 V$it[0:2]\nT0\n" );
    TEST_ASSERT_EQUAL_STRING( "V0,0,7\nOK\nV0,0,8\nOK\n", m.out.c_str() );
  }
  // Iteration inside a procedure body.
  {
    FlowMachine m; m.setup();
    m.run( "T10 L\"p\"\nT9 V1,2 R\"i\"\nP10 V$i\nT0\nT0\nT11 R\"p\"\n" );
    TEST_ASSERT_EQUAL_STRING( "V1\nOK\nV2\nOK\n", m.out.c_str() );
  }
}

// Sample.h parity: values hand-verified against the TS Sample (ts/ggggx/Sample.ts).
// Each axis restores its own coordinate after descending, so the second
// descent on an inner axis reads the original fractional centre: bilinear at
// the centre of a 3x3 [1..9] is 7 (an older in-place quirk gave 6.25).
void test_sample() {
  // 1-D buffer [10,20,30] (normalized coords; val = pos * size).
  auto *line = new ggg::Matrix<float,false,ggg::FloatTraits>( {3} );
  line->allocate();
  line->write( {10,20,30} );
  TEST_ASSERT_EQUAL_FLOAT( 10, ggg::Sample( line, {0.0}, 0, {"linear"} )[0] );
  TEST_ASSERT_EQUAL_FLOAT( 25, ggg::Sample( line, {0.5}, 0, {"linear"} )[0] );   // lerp px1,px2
  TEST_ASSERT_EQUAL_FLOAT( 20, ggg::Sample( line, {0.5}, 0, {"nearest"} )[0] );
  TEST_ASSERT_EQUAL_FLOAT( 10, ggg::Sample( line, {0.0}, 0, {"nearest"} )[0] );
  // fold filters (Sample args: filter, edges, footprint) over a whole-axis footprint
  std::vector<double> fp3 = { 3 };
  TEST_ASSERT_EQUAL_FLOAT( 30, ggg::Sample( line, {0.5}, 0, {"max"},  {}, fp3 )[0] );
  TEST_ASSERT_EQUAL_FLOAT( 10, ggg::Sample( line, {0.5}, 0, {"min"},  {}, fp3 )[0] );
  TEST_ASSERT_EQUAL_FLOAT( 60, ggg::Sample( line, {0.5}, 0, {"add"},  {}, fp3 )[0] );
  TEST_ASSERT_EQUAL_FLOAT( 20, ggg::Sample( line, {0.5}, 0, {"mean"}, {}, fp3 )[0] );
  // a point filter (linear/nearest) ignores the footprint and samples the centre
  TEST_ASSERT_EQUAL_FLOAT( 20, ggg::Sample( line, {0.5}, 0, {"nearest"}, {}, fp3 )[0] );

  // 3x3 [1..9]: normalized (0.5,0.5) is pixel (1.5,1.5), the mean of 5, 6, 8, 9.
  auto *src = new ggg::Matrix<float,false,ggg::FloatTraits>( {3,3} );
  src->allocate();
  src->write( {1,2,3,4,5,6,7,8,9} );
  TEST_ASSERT_EQUAL_FLOAT( 5,    ggg::Sample( src, {0.5,0.5}, 0, {"nearest"} )[0] );
  TEST_ASSERT_EQUAL_FLOAT( 7,    ggg::Sample( src, {0.5,0.5}, 0, {"linear"} )[0] );
  // per-axis filter: linear on X, nearest on Y -> 5.5
  TEST_ASSERT_EQUAL_FLOAT( 5.5,  ggg::Sample( src, {0.5,0.5}, 0, {"linear","nearest"} )[0] );

  // multi-channel: 3ch x 3px (dimension 1); linear half px0->px1 = [0.5,0.5,0].
  auto *rgb = new ggg::Matrix<float,false,ggg::FloatTraits>( {3,3} );
  rgb->allocate();
  rgb->write( {1,0,0, 0,1,0, 0,0,1} );
  auto c = ggg::Sample( rgb, {0, 1.0/6}, 1, {"linear"} );
  TEST_ASSERT_EQUAL_INT( 3, (int) c.size() );
  TEST_ASSERT_EQUAL_FLOAT( 0.5, c[0] );
  TEST_ASSERT_EQUAL_FLOAT( 0.5, c[1] );
  TEST_ASSERT_EQUAL_FLOAT( 0.0, c[2] );
}

// A position that is a whole pixel takes that pixel on every number type: the
// transform must not round it to just below, where the floor is the cell before.
template <class T>
void blitTakesWholePixels() {
  const auto cells = []( ggg::MatrixBaseT<T> &m, int i ) { return (int) m.readScalarFloat( i, 0 ); };

  for ( int n = 1; n <= 300; n++ ) {
    ggg::Matrix<typename T::Number, false, T> from( { n } ), to( { n } );
    from.allocate(); to.allocate();
    for ( int i = 0; i < n; i++ ) from.writeScalarFloat( i, i );
    ggg::BlitOptionsT<T> o;
    o.filter = { "nearest" };
    TEST_ASSERT_TRUE( ggg::Blit<T>( &to, &from, o ) );
    for ( int i = 0; i < n; i++ ) TEST_ASSERT_EQUAL_INT( i, cells( to, i ) );
  }

  ggg::Matrix<typename T::Number, false, T> from( { 3, 3 } ), to( { 3, 3 } );
  from.allocate(); to.allocate();
  for ( int i = 0; i < 9; i++ ) from.writeScalarFloat( i + 1, i );
  ggg::BlitOptionsT<T> o;
  o.mode = "affine";
  o.matrix = { 10, 11, 12, 13, 14, 15 };
  o.filter = { "nearest" };
  TEST_ASSERT_TRUE( ggg::Blit<T>( &to, &from, o ) );
  const int expected[] = { 1, 5, 9, 9, 1, 5, 5, 9, 1 };
  for ( int i = 0; i < 9; i++ ) TEST_ASSERT_EQUAL_INT( expected[i], cells( to, i ) );

  // 4/3 source texels a cell, in two taps 1/3 to each side: 2 + 4/3 - 1/3 is 3.
  ggg::Matrix<typename T::Number, false, T> thin( { 2, 3 } );
  thin.allocate();
  for ( int i = 0; i < 6; i++ ) thin.writeScalarFloat( i + 1, i );
  o.matrix = { 2, 0, 1, 0, 1, 0 };
  o.filter = { "add" };
  TEST_ASSERT_TRUE( ggg::Blit<T>( &to, &thin, o ) );
  const int folded[] = { 3, 4, 3, 7, 8, 7, 11, 12, 11 };
  for ( int i = 0; i < 9; i++ ) TEST_ASSERT_EQUAL_INT( folded[i], cells( to, i ) );
}
void test_blit_whole_pixels() {
  blitTakesWholePixels<ggg::DoubleTraits>();
  blitTakesWholePixels<ggg::FloatTraits>();
  blitTakesWholePixels<ggg::FixedTraits>();
}

// MatrixBlit (G40) end-to-end: drive the command and check the destination.
// Expected dest data mirrors the TS MatrixBlit.test.ts cases.
void test_blit() {
  MatrixCmdMachine m;
  m.addCommand( new ggg::MatrixWriteT<ggg::FloatTraits>() );
  m.addCommand( new ggg::MatrixBlitT<ggg::FloatTraits>() );

  auto *src = new ggg::Matrix<float,false,ggg::FloatTraits>( {3,3} ); src->allocate(); src->name = "src"; m.addRegister( src ); // 0
  auto *dst = new ggg::Matrix<float,false,ggg::FloatTraits>( {3,3} ); dst->allocate(); dst->name = "dst"; m.addRegister( dst ); // 1

  m.run( "G20 R0 V1,2,3,4,5,6,7,8,9\n" );

  auto expect = [&]( const float *e ) {
    for ( int i = 0; i < 9; i++ ) TEST_ASSERT_EQUAL_FLOAT( e[i], dst->readNumber( i ) );
  };
  const float ident[9]     = { 1,2,3,4,5,6,7,8,9 };
  const float subregion[9] = { 2,2,3,5,5,6,8,8,9 };
  const float flipx[9]     = { 3,2,1,6,5,4,9,8,7 };
  const float transpose[9] = { 1,4,7,2,5,8,3,6,9 };
  const float rotcw[9]     = { 7,4,1,8,5,2,9,6,3 };
  const float magnify[9]   = { 1,1,2,1,1,2,4,4,5 };
  const float added[9]     = { 11,12,13,14,15,16,17,18,19 };

  // default (no mode/coeffs) = full-source box = identity copy
  m.run( "G40 R0 W1\n" );
  expect( ident );

  // box sub-region [1,3] x [0,3] stretched, nearest (F1)
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"box\" M1,3,0,3 F1\n" );
  expect( subregion );

  // box flip: a reversed range [2.5,-0.5] mirrors axis 0 left<->right
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"box\" M2.5,-0.5,0,3 F1\n" );
  expect( flipx );

  // map transpose: dest0<-src1, dest1<-src0
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"map\" M1,0,3,0,0,3 F1\n" );
  expect( transpose );

  // map rotate 90 CW: swap axes + reverse the swapped-in range
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"map\" M1,2.5,-0.5,0,0,3 F1\n" );
  expect( rotcw );

  // half-extent box [0,1.5] nearest magnify (F1 = nearest by index)
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"box\" M0,1.5,0,1.5 F1\n" );
  expect( magnify );

  // per-axis filter F0,1: linear on X, nearest on Y
  const float perAxis[9] = { 1, 1.5f, 2, 1, 1.5f, 2, 4, 4.5f, 5 };
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"box\" M0,1.5,0,1.5 F0,1\n" );
  expect( perAxis );

  // names compose (comma-separated quoted strings): F"linear","nearest" == F0,1
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"box\" M0,1.5,0,1.5 F\"linear\",\"nearest\"\n" );
  expect( perAxis );

  // operator add onto a dest pre-filled with 10 (default full-source blit)
  m.run( "G20 R1 V10,10,10,10,10,10,10,10,10\n" );
  m.run( "G40 R0 W1 Q\"add\"\n" );
  expect( added );

  // minify, lerp with NO fold (1.5x box): footprint ignored, centre is just lerped
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"box\" M0,4.5,0,4.5 E1\n" );
  const float minLerp[9] = { 1, 2.5f, 3, 5.5f, 7, 7.5f, 7, 8.5f, 9 };
  expect( minLerp );

  // minify, explicit mean fold (2x box) anti-aliases the footprint
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"box\" M0,6,0,6 F2 E1\n" );
  const float minMean[9] = { 1, 2.5f, 3, 5.5f, 7, 7.5f, 7, 8.5f, 9 };
  expect( minMean );

  // minify: separable per-axis fold F4,2 = max-pool X, mean-pool Y (hold edge E1)
  m.run( "G20 R1 V0,0,0,0,0,0,0,0,0\n" );
  m.run( "G40 R0 W1 T\"box\" M0,6,0,6 F4,2 E1\n" );
  const float pooled[9] = { 1, 3, 3, 5.5f, 7.5f, 7.5f, 7, 9, 9 };
  expect( pooled );

  // missing source register -> failure (OK id + F5 = BufferNotFound)
  m.out.clear();
  m.run( "G40 R5 W1\n" );
  TEST_ASSERT_EQUAL_STRING( "OK F5\n", m.out.c_str() );

  delete src;
  delete dst;
}

// MatrixConvolve (G41) fixed-point accumulation. The language behaviour is in
// cases/convolve.yaml (run under float, double and fixed by test_conformance);
// this checks what the corpus cannot: Q8.8 (+/-127.99) partial sums that leave
// the range on the way to a result that fits are kept in the wide accumulator,
// not saturated at each step.
void test_convolve() {
  using Q = ggg::FixedQ8_8;
  using M = ggg::Matrix<Q, false, ggg::FixedQ8_8Traits>;
  M src( {3} ); src.allocate(); src.write( { 100, 100, -100 } );
  M ker( {3} ); ker.allocate(); ker.write( { 1, 1, 1 } );
  M dst( {3} ); dst.allocate();

  ggg::ConvolveOptions o;
  o.edges = { "zero" };
  ggg::Convolve<ggg::FixedQ8_8Traits>( &dst, &src, &ker, o );
  // centre: 100 + 100 - 100 = 100, although 100 + 100 overflows Q8.8
  TEST_ASSERT_EQUAL_INT( 100 * 256, dst.readNumber( 1 ).raw() );
  // left edge: 100 + 100 = 200 does not fit, so it clamps once, at the end
  TEST_ASSERT_EQUAL_INT( 32767, dst.readNumber( 0 ).raw() );

  // normalized: (100 + 100 - 100) / 3, rounded to the nearest Q8.8 step
  o.mode = ggg::ConvolveOpt::Normalized;
  ggg::Convolve<ggg::FixedQ8_8Traits>( &dst, &src, &ker, o );
  TEST_ASSERT_EQUAL_INT( 8533, dst.readNumber( 1 ).raw() );   // 33.33 * 256

  // the destination may not be the source or the kernel
  TEST_ASSERT_FALSE( ggg::convolveCanRun<ggg::FixedQ8_8Traits>( &src, &src, &ker, o ) );
  TEST_ASSERT_FALSE( ggg::convolveCanRun<ggg::FixedQ8_8Traits>( &ker, &src, &ker, o ) );
  TEST_ASSERT_TRUE( ggg::convolveCanRun<ggg::FixedQ8_8Traits>( &dst, &src, &ker, o ) );
}

// Infinity is not a conformance case -- JSON has no Infinity literal, so
// golden.json cannot carry it and the generated header would emit an undeclared
// identifier. Asserted here (and in ts-test) instead.
void test_unitary_infinity() {
  RefMachine m; m.setup();

  m.run( "P10 V\xE2\x88\x9E\n" );                     // ∞
  TEST_ASSERT_EQUAL_STRING( "V\xE2\x88\x9E\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V-\xE2\x88\x9E\n" );                    // -∞
  TEST_ASSERT_EQUAL_STRING( "V-\xE2\x88\x9E\nOK\n", m.out.c_str() );

  m.out.clear();
  m.run( "P10 V1e309\n" );                             // overflow renders alike
  TEST_ASSERT_EQUAL_STRING( "V\xE2\x88\x9E\nOK\n", m.out.c_str() );

  // NaN is ∅, and a range with one in it is one ∅. As an index it names no cell.
  m.out.clear();
  m.run( "P10 V\xE2\x88\x85,-\xE2\x88\x85,0:\xE2\x88\x85,\xE2\x88\x85*2,$r[\xE2\x88\x85],7\n" );
  TEST_ASSERT_EQUAL_STRING( "V\xE2\x88\x85,\xE2\x88\x85,\xE2\x88\x85,\xE2\x88\x85,7\nOK\n", m.out.c_str() );

  // A letter where a value was expected is the CODE of the next argument, so V
  // is empty and Q carries the 5. Not a conformance case: the corpus decoder
  // reads values from V args, so it cannot express this output.
  m.out.clear();
  m.run( "P10 VQ5\n" );
  TEST_ASSERT_EQUAL_STRING( "Q5\nOK\n", m.out.c_str() );

  // "inf" is not GGG: V is empty, I takes the unitary n (-1), F is empty.
  m.out.clear();
  m.run( "P10 Vinf\n" );
  TEST_ASSERT_EQUAL_STRING( "I-1\nOK\n", m.out.c_str() );
}

// Run all tests
int main() {
  UNITY_BEGIN();
  RUN_TEST(test_unitary_infinity);
  RUN_TEST(test_norm_compare);
  RUN_TEST(test_matrix_int);
  RUN_TEST(test_matrix_norm);
  RUN_TEST(test_matrix_vec);
  RUN_TEST(test_fixed_presets);
  RUN_TEST(test_fixed_math);
  RUN_TEST(test_fixed_sinlut);
  RUN_TEST(test_matrix_commands);
  RUN_TEST(test_matrix_locked);
  RUN_TEST(test_memory_and_reset);
  RUN_TEST(test_matrix_text);
  RUN_TEST(test_decimals);
  RUN_TEST(test_text_commands);
  RUN_TEST(test_matrix_lifetime);
  RUN_TEST(test_work);
  RUN_TEST(test_stored_values_survive);
  RUN_TEST(test_doc_commands);
  RUN_TEST(test_string_arg);
  RUN_TEST(test_references);
  RUN_TEST(test_flow_procedures);
  RUN_TEST(test_flow_jumps);
  RUN_TEST(test_flow_conditionals);
  RUN_TEST(test_flow_iteration);
  RUN_TEST(test_sample);
  RUN_TEST(test_blit);
  RUN_TEST(test_blit_whole_pixels);
  RUN_TEST(test_convolve);
  RUN_TEST(test_conformance);
  RUN_TEST(test_conformance_double);
  RUN_TEST(test_conformance_fixed);
  RUN_TEST(test_fixed_number_machine);
  RUN_TEST(test_stream_host_sources);
  RUN_TEST(test_stream_host_sinks);
  RUN_TEST(test_stream_host_text);
  RUN_TEST(test_stream_host_binding);
  RUN_TEST(test_stream_limits);
  UNITY_END();
  return 0;
}
