// Flow control (gggtx, the T codes) with the core machine, and nothing else: no
// graphics, PNG or stream code. A host that only runs programs builds its own
// machine from these plus its own commands:
//
//   new Machine( { commands: { ...gggtxFlowCommands, ...myCommands } } )
//
// Buffer commands (G30, G20, ...) are GXCommands, from "gggcode" itself.

import Machine from "./ggg/Machine"
export { Machine }
export type { MachineProps } from "./ggg/Machine"

export { GGG, Hooks } from "./ggg/Language"
export {
  gggtxFlowCommands,
  gggtxCodes,
  ProcedureRegisterDomain,
  TProcedure,
} from "./gggtx/gggtxCommands"
export { default as gggtxCommands } from "./gggtx/gggtxCommands"
