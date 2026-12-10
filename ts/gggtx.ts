// The core machine with flow control (gggtx, the T codes) and buffers, and
// nothing else: no image, PNG or stream code. A host that only runs programs
// builds its own machine from these plus its own commands:
//
//   new Machine( { commands: { ...gggtxFlowCommands, ...GXCommands, ...mine } } )
//
// A host makes its own buffers with Matrix and adds them to the machine's
// register list ( machine.getRegisterList( Matrix ) ).

import Machine, { MachineEvents } from "./ggg/Machine"
export { Machine, MachineEvents }
export type { MachineProps, MachineLimits, LineEvent, BlockEvent, PassEvent } from "./ggg/Machine"

import Matrix from "./ggg/Matrix"
export { Matrix }

export { GGG, GGGFail, Hooks } from "./ggg/Language"
export type { Command, Commands, HookArgs, Token } from "./ggg/Language"
export {
  gggtxFlowCommands,
  gggtxCodes,
  ProcedureRegisterDomain,
  TProcedure,
} from "./gggtx/gggtxCommands"
export { default as gggtxCommands } from "./gggtx/gggtxCommands"
export { GXCommands } from "./ggggx/GXCommands"
