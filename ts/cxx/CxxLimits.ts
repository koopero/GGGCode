//
// Source of truth for the generated C++ machine limits (cxx/include/ggg/Limits.h).
// These are embedded/build-time constraints specific to the C++ implementation
// (the TS runtime grows its structures dynamically and does not need them).
//
export const CxxMachineLimits = {
  // Axes in one buffer's shape.
  maxAxes: 8,
  maxBuffer: 1024,
  maxOperations: 1024,
  maxRegisters: 256,
  maxRegisterSize: 0x10000,
  // Values solved for one line, across its arguments, as in TS.
  maxValues: 0x10000,
  // Upper bound on queued procedure-body lines (flow control), guarding against
  // runaway recursion / unbounded queue growth when re-running procedures.
  maxQueue: 1024,
  // Upper bound on procedures exported as asynchronous (T12) at once.
  maxAsync: 16,
  // Values one gggsx stream can hold; also a stream's default capacity.
  maxStream: 256,
  // Work for one line of the host's and all it sets running (cxx/include/Work.h).
  maxWork: 0x400000,
  // Characters in one line, comments left out.
  maxLineLength: 0x10000,
  // Bytes a program may hold (cxx/include/Memory.h): in all, and per pool. The
  // pools together stay under maxMemory, so a program that fills one can still
  // use the others. A small device sets its own, below the memory it has free.
  maxMemory: 0x1000000,
  maxMatrixMemory: 0xC00000,
  maxProcedureMemory: 0x100000,
  maxStreamMemory: 0x100000,
}
