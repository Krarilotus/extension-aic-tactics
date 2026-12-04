from pathlib import Path
from lupa import LuaRuntime

ROOT = Path(__file__).resolve().parents[1]


def runtime():
    lua = LuaRuntime()
    lua.globals().root = ROOT.as_posix()
    lua.execute('''
      package.path=root..'/?.lua;'..package.path
      -- This fixture isolates interval ownership. Shared native discovery has
      -- its own real-executable and failure-before-write checks.
      package.loaded['native-bindings']={initialize=function()end,
        requireBindings=function()end,publish=function()end}
      messages={}
      log=function(level,message) messages[#messages+1]=message end
      package.loaded['config.grace']={preflight=function()end}
      package.loaded['aicTactics.dll']={configurationSize=352,configuration=0x3100000,legacyWallCounts=0x3200000,
        rangedSortie=0x3300000,meleeSortie=0x3300100,
        game={players=0x115BDF8,rangedSortieNative=0x4CD560,meleeSortieNative=0x4CD690,
          recruitmentSites={interval=0x4D3B41,ranged=0x4D543B,melee=0x4D5443,opportunity=0x4D3BA5}}}
      package.loaded['native-recruitment']={legacyCounter=function()return 0x4100000 end}
      configFinal={}
      memory,writes,allocations={},{},{}
      memory[0x4D34AB]=0x7DA83D81;memory[0x4D34AF]=0xFE;memory[0x4D34B0]=1
      memory[0x4D34B1]=4800;memory[0x4D34B5]=0x7D;memory[0x4D34B6]=8
      local interval={0x8B,0x84,0xAA,0x64,1,0,0,0x8B,0xE8,0xF7,0xDD,0x1B,0xED,0x83,0xC5,2}
      for i,v in ipairs(interval) do memory[0x4D3B40+i]=v end
      memory[0x4D543B]=0xE8;memory[0x4D543C]=0x4CD560-0x4D5440
      memory[0x4D5443]=0xE8;memory[0x4D5444]=0x4CD690-0x4D5448
      memory[0x4D3BA5]=0x8B;memory[0x4D3BA6]=0x86;memory[0x4D3BA7]=0x115EEF0
      core={readByte=function(a)return memory[a] end,readInteger=function(a)return memory[a] end,
        writeInteger=function(a,v)memory[a]=v end,
        AOBScan=function(pattern)
          if pattern:sub(1,5)=='57 8B' then return 0x4D5438 end
          if pattern:sub(1,5)=='8B 86' then return 0x4D3BA5 end
          if pattern:sub(1,5)=='53 55' then return 0x500180 end
          if pattern:sub(1,5)=='53 8B' then return 0x4CC840 end
          return foreignInterval and 0 or 0x4D3B41
        end,
        allocateAssembly=function(text,symbols)
          allocations[#allocations+1]=text;return 0x3000000
        end,
        callTo=function(target)return function(site)return 0xE8,target-site-5 end end,
        jmpTo=function(target)return function(site)return 0xE9,target-site-5 end end,
        writeCode=function(address,bytes)
          writes[#writes+1]=address
          memory[address],memory[address+1]=bytes[1](address)
        end}
      native=require('native').new()
    ''')
    return lua


def test_default_does_not_install_interval_override():
    runtime().execute('assert(#writes==0 and #allocations==0)')


def test_siege_payment_hooks_use_verified_owner_sites():
    runtime().execute('''
      local game=native.game
      game.siegeBuildingOwner=0x500000
      game.siegeGoldSub=0x500100
      game.siegeBuildingAdmission=0x500080
      game.siegeResourceBypassAddress=0x554930
      game.siegeBuildingFailureExit=0x500090
      game.buildings=0x110700
      game.siegeGoldAddress=0x110500
      game.siegeDirectSpawn=0x500200
      game.siegePlacementFail=0x110600
      game.siegeAnglePlacedBuilding=0x110604
      game.siegeDirectExit=0x500300
      game.siegeAssaultPlacementCall=0x500400
      game.siegePlaceTent=0x500500
      game.siegeAssaultBatchCall=0x500600
      game.siegeAssaultBatch=0x500700
      memory[game.siegeAssaultBatchCall]=0xE8
      memory[game.siegeAssaultBatchCall+1]=game.siegeAssaultBatch-game.siegeAssaultBatchCall-5
      memory[game.siegeAssaultPlacementCall]=0xE8
      memory[game.siegeAssaultPlacementCall+1]=game.siegePlaceTent-game.siegeAssaultPlacementCall-5
      game.siegeChargeCall,game.siegeCharge=0x500460,0x500b00
      memory[game.siegeChargeCall]=0xE8
      memory[game.siegeChargeCall+1]=game.siegeCharge-game.siegeChargeCall-5
      native.chargeSiegePlacement=0x3106000
      game.siegeTentWalkCall=0x500450
      memory[game.siegeTentWalkCall]=0xE8
      memory[game.siegeTentWalkCall+1]=0x500900-game.siegeTentWalkCall-5
      game.siegeTentAreaTest=0x500480
      game.areaMap,game.areaPathFinder,game.areaRoute=0x110800,0x110900,0x500a00
      memory[game.siegeTentAreaTest+10]=game.areaMap
      memory[game.siegeTentAreaTest+0x1f]=game.areaPathFinder
      memory[game.siegeTentAreaTest+0x23]=0xE8
      memory[game.siegeTentAreaTest+0x24]=game.areaRoute-game.siegeTentAreaTest-0x28
      native.recordTentWalk=0x3105000
      for i,byte in ipairs({0x53,0xB9,0,0,0,0,0x89,0x96,0x30,0x49,0x55,0}) do
        memory[game.siegeBuildingAdmission+i-1]=byte
      end
      memory[game.siegeBuildingAdmission+8]=game.siegeResourceBypassAddress
      memory[game.siegeGoldSub]=0x29
      memory[game.siegeGoldSub+1]=0x82
      memory[game.siegeGoldSub+2]=game.siegeGoldAddress
      for i,byte in ipairs({0x8B,0x44,0x24,0x3C,0x8B,0x7C,0x24,0x44}) do
        memory[game.siegeDirectSpawn+i-1]=byte
      end
      native.siegeResourceAdmission=0x3101000
      native.siegePaymentEnabledForGoldOffset=0x3102000
      native.placeSiegeTentAndRecoverEngineers=0x3103000
      native.buildLargerSiegeForce=0x3104000
      native.preflightSiegePayment()
      native.activateSiegePayment()
      assert(#allocations==5 and #writes==7)
      native.preflightSiegePayment()
      native.activateSiegePayment()
      assert(#allocations==5 and #writes==7)
      memory[game.siegeAssaultPlacementCall+1]=0x500600-game.siegeAssaultPlacementCall-5
      assert(not pcall(native.preflightSiegePayment))
      assert(#writes==7)
    ''')


def test_larger_assault_uses_verified_native_batch_and_recovery_calls():
    runtime().execute('''
      local game=native.game
      game.siegeAssaultPlacementCall=0x500400
      game.siegePlaceTent=0x500500
      game.siegeAssaultBatchCall=0x500600
      game.siegeAssaultBatch=0x500700
      memory[game.siegeAssaultPlacementCall]=0xE8
      memory[game.siegeAssaultPlacementCall+1]=game.siegePlaceTent-game.siegeAssaultPlacementCall-5
      memory[game.siegeAssaultBatchCall]=0xE8
      memory[game.siegeAssaultBatchCall+1]=game.siegeAssaultBatch-game.siegeAssaultBatchCall-5
      game.siegeChargeCall,game.siegeCharge=0x500460,0x500b00
      memory[game.siegeChargeCall]=0xE8
      memory[game.siegeChargeCall+1]=game.siegeCharge-game.siegeChargeCall-5
      native.chargeSiegePlacement=0x3106000
      game.siegeTentWalkCall=0x500450
      memory[game.siegeTentWalkCall]=0xE8
      memory[game.siegeTentWalkCall+1]=0x500900-game.siegeTentWalkCall-5
      game.siegeTentAreaTest=0x500480
      game.areaMap,game.areaPathFinder,game.areaRoute=0x110800,0x110900,0x500a00
      memory[game.siegeTentAreaTest+10]=game.areaMap
      memory[game.siegeTentAreaTest+0x1f]=game.areaPathFinder
      memory[game.siegeTentAreaTest+0x23]=0xE8
      memory[game.siegeTentAreaTest+0x24]=game.areaRoute-game.siegeTentAreaTest-0x28
      native.recordTentWalk=0x3105000
      native.placeSiegeTentAndRecoverEngineers=0x3103000
      native.buildLargerSiegeForce=0x3104000
      native.preflightLargerSiegeForce()
      native.activateLargerSiegeForce()
      native.preflightLargerSiegeForce()
      native.activateLargerSiegeForce()
      assert(#writes==4 and #allocations==2)
      memory[game.siegeAssaultBatchCall+1]=0x500800-game.siegeAssaultBatchCall-5
      assert(not pcall(native.preflightLargerSiegeForce))
    ''')


def test_native_interval_gets_no_override():
    runtime().execute('''
      native.activate()
      for _,address in ipairs(writes) do assert(address~=0x4D3B41 and address~=0x4D3B48) end
    ''')


def test_legacy_interval_stays_and_weighted_roles_reload_theirs_once():
    runtime().execute('''
      for i,v in ipairs({0xB8,1,0,0,0,0x90,0x90}) do memory[0x4D3B40+i]=v end
      native.activate();native.activate()
      local chained=0
      for _,address in ipairs(writes) do
        assert(address~=0x4D3B41)
        if address==0x4D3B48 then chained=chained+1 end
      end
      assert(chained==1 and allocations[2]:find('mov eax, dword [edx + ebp * 4 + 0x164]',1,true))
      native.preflight()
    ''')


def test_foreign_interval_patch_rejected_before_write():
    runtime().execute('''
      memory[0x4D3B41]=0xE9
      native.activate()
      native.activate()
      assert(native.unavailableFeatures.Recruitment and #messages==2)
      assert(messages[2]:find('weighted recruitment',1,true))
      assert(#writes==0 and #allocations==0)
    ''')
