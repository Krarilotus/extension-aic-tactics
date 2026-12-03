from test_state import state


def test_extreme_high_unit_ids_and_saved_member_cursors_round_trip():
    state().execute('''
      native.game.unitCapacity=10000
      native.game.tribeMemberWords=625
      native.game.tribeStride=0x688
      memory[native.combatCensus+48]=1
      memory[native.combatCensus+48+4]=9999
      memory[native.combatCensus+48+8]=123
      memory[native.reserves+196+16]=624
      memory[native.raidStates+96+8]=624
      memory[native.defenseTypeCounts+(80+22)*4]=9000
      local bytes=state.capture()
      state.restore(bytes)
      assert(state.capture()==bytes)
      local before=writes
      native.game.unitCapacity=2500
      native.game.tribeMemberWords=157
      native.game.tribeStride=0x334
      assert(not pcall(state.restore,bytes) and writes==before)
    ''')


def test_extreme_cursor_past_native_membership_is_rejected_before_writes():
    state().execute('''
      native.game.unitCapacity=10000;native.game.tribeMemberWords=625
      for _,address in ipairs({native.reserves+196+16,native.raidStates+96+8}) do
        memory[address]=625
        local before=writes
        assert(not pcall(state.restore,state.capture()) and writes==before)
        memory[address]=0
      end
    ''')


def test_army_restore_hands_reconciliation_to_the_native_owner():
    state().execute('''
      native.restoreReserves=190900
      local calls=0
      core.exposeCode=function(address)
        return function()
          if address==native.restoreReserves then
            assert(memory[native.reserves+196+20]==1249 and memory[native.reserves+196+24]==123)
            calls=calls+1
          end
        end
      end
      local owner=require('state').new(native,true,version)
      memory[native.reserves+196+20]=1249
      memory[native.reserves+196+24]=123
      owner.restore(owner.capture())
      assert(calls==1)
    ''')
