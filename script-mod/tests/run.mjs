import { LuauState } from 'luau-web'
import { readFileSync } from 'fs'
const [harness, mod, scenario] = process.argv.slice(2).map(p => readFileSync(p, 'utf8'))
const state = await LuauState.createAsync({ print: (...a) => console.log(...a) })
const src = 'VERSION = "' + (process.env.DISC || 'ntsc') + '"\n' + harness + '\nlocal function run_mod()\n' + mod.replace(/^--!strict\n/, '') + '\nend\nrun_mod()\n' + scenario
const fn = state.loadstring(src, 'test', true)
fn()
