from pathlib import Path
from lupa import LuaRuntime

ROOT = Path(__file__).resolve().parents[1]


def state():
    lua = LuaRuntime()
    lua.globals().root = ROOT.as_posix()
    lua.execute('''
      package.path=root..'/?.lua;'..package.path
      memory,writes,exposed={},0,{}
      native={configurationSize=352,configuration=10000,defenseTypeCounts=20000,unavailableFeatures={},
        siegePaymentPolicy=190200,siegePaymentFallback=190300,
        siegeHarassFallback=190400,siegeHarassMinimumFallback=190404,
        siegeHarassPolicy=190500,siegeHarassMinimum=190600,
        siegeHarassPlans=190700,siegeHarassPlanSize=36,
        largeSiegeFallback=191100,
        largeSiegePolicy=191200,
        patrolOrders=191400,patrolFormation=191500,patrolSpacing=191600,
        patrolOrdersFallback=191700,patrolFormationFallback=191704,patrolSpacingFallback=191708,
        detachedGroups=200000,detachedGroupSize=48,
        lordHuntRetarget=4000000,lordHuntSiege=4000100,lordHuntSwitch=4000200,
        lordHuntShare=4000300,lordHuntSplit=4000400,
        lordHuntRetargetFallback=4000500,lordHuntSiegeFallback=4000504,lordHuntSwitchFallback=4000508,
        lordHuntShareFallback=4000512,lordHuntSplitFallback=4000516,
        lordHunts=4001000,lordHuntStateSize=76,lordHuntCensus=4002000,lordHuntCensusSize=1544,
        lordHuntUnits=4020000,
        patrolExtraGroups=191800,patrolMinSize=191900,patrolRadius=192000,siegeScreen=192100,
        siegeScreenForward=192200,patrolExtraGroupsFallback=192300,patrolMinSizeFallback=192304,
        patrolRadiusFallback=192308,siegeScreenFallback=192312,siegeScreenForwardFallback=192316,
        siegeScreenExtraGroups=192400,siegeScreenExtraGroupsFallback=192320,
        patrolRoutes=210000,patrolRouteSize=40,
        allySettings=220000,allyFallback=221000,allyStates=221100,allyStateSize=264,
        nativeBindings=230000,allyBindings=231000,
        game={gameTick=0x1FE7DA8,initialDefenseTicks=0x4D34B1,aicRecords=0x23FC8E8+676,unitCapacity=2500,buildingCapacity=2000,tribeMemberWords=157,players=0x115BDF8,tribes=0x1667F78,tribeStride=0x334,
          resolved={Layout=true}},
        defenseCensusTick=23000,defenseCensusValid=23004, legacyTargetPolicy=23008,
        incidentSize=2632,combatCensusTick=24000,combatCensusValid=24004,
        combatCensus=25000,targetStates=26000,targetLifecycle=27000,incidents=30000,
        reserveSize=196,reserves=60000,reserveGroupOwner=65000,reserveGroupUID=71000,
        raidStateSize=96,raidStates=80000,raidGroupCensus=82000,
        raidUnitPower=90000,raidStaticDefenses=130000,raidBuildingCensusTick=170000,
        raidBuildingCensusValid=170004,raidCountActive=170008,normalizeRaidCount=170012,
        captureIntegrityWithIdentity=180000,
        observeIntegrityBoundaryWithIdentity=180008,integrityDigest=180004,
        preflightCombat=function()combatPreflights=(combatPreflights or 0)+1 end,
        activateCombat=function()combatActivations=(combatActivations or 0)+1 end}
      version='0.0.20'
      core={readInteger=function(a)return memory[a] or 0 end,
        readString=function(a,n)
          local result={}
          for i=0,n-1,4 do
            local v=memory[a+i] or 0
            if v<0 then v=v+4294967296 end
            for b=1,4 do result[#result+1]=string.char(v%256);v=math.floor(v/256) end
          end
          return table.concat(result)
        end,
        exposeCode=function(address)return function(...)exposed[#exposed+1]={address,...} end end,
        readSmallInteger=function(a)return memory[a] or 0 end,
        writeInteger=function(a,v)memory[a]=v;writes=writes+1 end,
        setMemory=function(a,v,n)for i=0,n-1,4 do memory[a+i]=v end end}
      state=require('state').new(native,true,version)
      memory[native.configuration+4*352]=1
      memory[native.configuration+4*352+280]=1
      memory[native.defenseCensusTick]=1234
      memory[native.defenseCensusValid]=1
      memory[native.defenseTypeCounts+(80+22)*4]=7
      memory[native.defenseTypeCounts+(80+24)*4]=3
    ''')
    return lua


def test_exact_census_continuation_and_unsigned_clock():
    state().execute('''
      local bytes=state.capture()
      memory[native.defenseTypeCounts+(80+22)*4]=0
      memory[native.defenseCensusValid]=0
      state.restore(bytes)
      assert(state.capture()==bytes)
      memory[native.defenseCensusTick]=-1
      bytes=state.capture();state.restore(bytes)
      assert(memory[native.defenseCensusTick]==-1 and state.capture()==bytes)
    ''')


def test_siege_payment_choice_is_part_of_save_identity():
    state().execute('''
      local original=state.identity()
      memory[native.siegePaymentPolicy+4*4]=2
      assert(state.identity()~=original)
      memory[native.siegePaymentPolicy+4*4]=0
      memory[native.siegePaymentFallback]=1
      assert(state.identity()~=original)
    ''')


def test_siege_harassment_policy_and_plan_round_trip():
    state().execute('''
      local original=state.identity()
      memory[native.siegeHarassPolicy+4*4]=2
      assert(state.identity()~=original)
      memory[native.siegeHarassPolicy+4*4]=0
      memory[native.siegeHarassMinimum+4*4]=1
      assert(state.identity()~=original)
      memory[native.siegeHarassPlans+4*(1*9+0)]=2
      memory[native.siegeHarassPlans+4*(1*9+5)]=1
      local bytes=state.capture()
      memory[native.siegeHarassPlans+4*(1*9+0)]=0
      state.restore(bytes)
      assert(memory[native.siegeHarassPlans+4*(1*9+0)]==2)
      assert(state.capture()==bytes)
    ''')


def test_larger_force_policy_is_part_of_saved_identity():
    state().execute('''
      local original=state.identity()
      memory[native.largeSiegePolicy+4*4]=2
      assert(state.identity()~=original)
      memory[native.largeSiegePolicy+4*4]=0
      assert(state.identity()==original)
    ''')


def test_bad_payload_does_not_write_and_changed_settings_keep_every_player():
    state().execute('''
      -- Player 1 plays AI 4 and player 2 AI 9; both prepare during attacks and
      -- have a deployed reserve group, an attack target and a siege plan.
      memory[native.game.players+0x2300+0x39F4]=5
      memory[native.game.players+0x2300+2*0x39F4]=10
      memory[native.configuration+4*352+316]=1
      memory[native.configuration+9*352+316]=1
      for player=1,2 do
        memory[native.reserves+player*196]=1
        memory[native.reserves+player*196+20]=40+player
        memory[native.targetStates+player*12]=3
        memory[native.targetLifecycle+player*4]=1
        memory[native.siegeHarassPlans+player*36]=3
      end
      local bytes=state.capture()
      for _,bad in ipairs({bytes:sub(2),bytes..'x','bad'}) do
        assert(not pcall(state.restore,bad) and writes==0)
      end
      local bad=bytes:sub(1,#bytes-4)..string.char(255,255,255,127)
      assert(not pcall(state.restore,bad) and writes==0)
      local function kept(player)
        return memory[native.reserves+player*196]==1 and memory[native.reserves+player*196+4]==0
          and memory[native.reserves+player*196+20]==40+player
          and memory[native.targetStates+player*12]==3 and memory[native.targetLifecycle+player*4]==1
          and memory[native.siegeHarassPlans+player*36]==3
      end
      -- Changed settings or AIC values of AI 4, or a changed setting for all
      -- AIs, keep every player's records.
      for _,change in ipairs({{native.configuration+4*352+280,0},{native.configuration+4*352+284,800},
          {0x23FC8E8+676+3*676+0x184,24},{native.siegeHarassPolicy+4*4,1},{0x4D34B1,800}}) do
        local saved=memory[change[1]]
        memory[change[1]]=change[2]
        state.restore(bytes)
        assert(kept(1) and kept(2))
        memory[change[1]]=saved
      end
      require('state').new(native,false,version).restore(bytes)
      assert(kept(1) and kept(2))
    ''')


def test_native_old_save_and_new_match_initialization():
    state().execute('''
      memory[0x1FE7DA8]=1000
      assert(state.callbacks.isRequired())
      for _,tick in ipairs({0,1000}) do
        memory[0x1FE7DA8]=tick
        -- A save without policy state loads with empty policy state.
        assert(pcall(state.callbacks.validate,nil,{loadKind='save',exists=function()return false end}))
        state.callbacks.initialize(nil,{kind='save'})
        assert(memory[native.defenseCensusValid]==0)
      end
      -- Maps can contain an editor tick; only the owner's file context admits them.
      state.callbacks:initialize({kind='map'})
      assert(memory[native.defenseCensusValid]==0)
      assert(memory[native.defenseTypeCounts+(80+22)*4]==0)
      memory[0x1FE7DA8]=1000
      memory[native.configuration+4*352]=0
      assert(not state.callbacks.isRequired())
      state.callbacks.initialize()
      assert(memory[native.defenseCensusValid]==0)
    ''')


def test_default_on_siege_fallback_requires_state_but_map_starts_fresh():
    state().execute('''
      native.safePlacementFallback=190000
      memory[native.safePlacementFallback]=1
      memory[native.configuration+4*352]=0
      assert(state.callbacks.isRequired())
      local onIdentity=state.identity()
      local missing={loadKind='save',exists=function()return false end}
      assert(pcall(state.callbacks.validate,state.callbacks,missing))
      state.callbacks:initialize({kind='map'})
      memory[native.safePlacementFallback]=0
      assert(not state.callbacks.isRequired())
      assert(state.identity()~=onIdentity)
    ''')


def test_engineer_role_module_switch_enters_save_identity():
    state().execute('''
      native.engineerRoleFallback=190100
      memory[native.configuration+4*352]=0
      memory[native.engineerRoleFallback]=1
      assert(state.callbacks.isRequired())
      local enabled=state.identity()
      memory[native.engineerRoleFallback]=0
      assert(not state.callbacks.isRequired())
      assert(state.identity()~=enabled)
      state.callbacks:initialize({kind='map'})
      assert(not state.callbacks.isRequired())
    ''')


def test_existing_map_owner_callbacks_share_the_exact_snapshot():
    state().execute('''
      local saved,path
      state.callbacks:serialize({put=function(self,p,data)path=p;saved=data end})
      memory[native.defenseTypeCounts+(80+22)*4]=0
      state.callbacks:deserialize({exists=function(self,p)return p==path end,
        get=function(self,p)assert(p==path);return saved end})
      assert(state.capture()==saved)
    ''')


def test_saved_combat_reserve_and_raid_state_survives_exactly():
    state().execute('''
      memory[native.incidents+2632]=1
      memory[native.reserves+196]=1
      memory[native.reserves+196+12]=21
      memory[native.reserves+196+16]=155
      memory[native.raidStates+96]=3
      memory[native.raidStates+96+4]=5
      memory[native.raidStates+96+8]=1
      memory[native.raidStates+96+12]=15
      memory[native.raidStates+96+32]=1 -- RandomNearby local-clear phase
      memory[native.raidUnitPower+(1024+19)*4]=500
      memory[native.raidStaticDefenses+(2048+20)*4]=4
      memory[native.raidBuildingCensusTick]=1234
      memory[native.raidBuildingCensusValid]=1
      local bytes=state.capture()
      state.callbacks:initialize({kind='map'})
      state.restore(bytes)
      assert(state.capture()==bytes)
      assert(memory[native.raidStates+96+12]==15 and memory[native.raidStates+96+32]==1
        and memory[native.raidStates+96+4]==5 and memory[native.raidStates+96+8]==1
        and memory[native.reserves+196+16]==155)
      assert(memory[native.raidUnitPower+(1024+19)*4]==500)
    ''')


def test_invalid_late_state_rejected_before_any_write():
    state().execute('''
      for _,entry in ipairs({{native.reserves+196+12,22},{native.raidStates+96+12,16},
          {native.raidStates+96+8,2},{native.raidStates+96+16+16,8},{native.combatCensusValid,2},
          {native.incidents+2632,2},{native.raidStaticDefenses+4096,8001}}) do
        memory[entry[1]]=entry[2]
        local invalid=state.capture()
        memory[entry[1]]=0
        writes=0
        assert(not pcall(state.restore,invalid) and writes==0)
      end
      local bytes=state.capture()
      writes=0
      local captured
      state.callbacks:capture({put=function(_,_,data)captured=data end})
      assert(captured==bytes and writes==0)
      -- Admission refuses an invalid save before any module restores.
      memory[native.reserves+196+12]=22
      local invalid=state.capture()
      memory[native.reserves+196+12]=0
      writes=0
      local reader={exists=function()return true end,get=function()return invalid end}
      assert(not pcall(state.callbacks.validate,state.callbacks,reader) and writes==0)
      -- With every feature off, a reserve or split raid group still requires
      -- this module, and its restore installs the combat hooks.
      memory[native.configuration+4*352]=0
      assert(not state.callbacks.isRequired())
      memory[native.raidStates+96+16]=7
      assert(state.callbacks.isRequired())
      memory[native.raidStates+96+16]=0
      memory[native.reserves+196+20]=41
      assert(state.callbacks.isRequired())
      local valid=state.capture()
      reader.get=function()return valid end
      combatActivations=0
      -- A fresh process validates before any feature has resolved the Layout owner.
      local pools={unitCapacity=2500,buildingCapacity=2000,tribeMemberWords=157}
      for name in pairs(pools) do native.game[name]=nil end
      native.game.resolved={}
      package.loaded['native-layout']={resolve=function()return pools end}
      state.callbacks:validate(reader)
      assert(native.game.resolved.Layout==true and native.game.unitCapacity==2500)
      combatPreflights=0
      state.callbacks:deserialize(reader)
      assert(combatActivations==1 and state.capture()==valid)
      -- An owned restore is refused before any write when attack control
      -- fails its preflight or its install.
      local preflight,activate=native.preflightCombat,native.activateCombat
      state.callbacks:validate(reader)
      assert(combatPreflights==1)
      native.preflightCombat=function()native.unavailableFeatures.Combat=true end
      writes=0
      assert(not pcall(state.callbacks.validate,state.callbacks,reader) and writes==0)
      native.unavailableFeatures.Combat=nil
      native.preflightCombat=preflight
      native.activateCombat=function()native.unavailableFeatures.Combat=true end
      state.callbacks:validate(reader)
      assert(not pcall(state.callbacks.deserialize,state.callbacks,reader) and writes==0)
      native.unavailableFeatures.Combat=nil
      native.activateCombat=activate
      -- An unowned format-19 save with every feature off restores without the
      -- combat hooks; the raid census is normalized through the published Layout.
      memory[native.reserves+196+20]=0
      memory[native.raidStates+96+8]=1
      local unowned=state.capture()
      reader.get=function()return unowned end
      combatActivations,exposed=0,{}
      state.callbacks:validate(reader)
      state.callbacks:deserialize(reader)
      local published,normalized=false
      for index=0,127 do
        if memory[native.nativeBindings+index*4]==native.game.players then published=true end
      end
      for _,call in ipairs(exposed) do if call[1]==native.normalizeRaidCount then normalized=call[2] end end
      assert(combatActivations==0 and published and normalized==0)
    ''')


def test_native_only_optional_state_does_not_impose_new_package_requirement():
    state().execute('''
      memory[native.configuration+4*352]=0
      local bytes=state.capture()
      local reader={exists=function()return true end,get=function()return bytes end}
      local other=require('state').new(native,false,version)
      other.callbacks:validate(reader)
      assert(writes==0)
      reader.required=true
      -- A save made with other AIC settings is admitted.
      other.callbacks:validate(reader)
      assert(writes==0)
      reader.exists=function()return false end
      assert(not pcall(state.callbacks.validate,state.callbacks,reader) and writes==0)
    ''')


def test_patrol_settings_enter_match_identity_but_not_save_admission():
    state().execute('''
      local saveIdentity,matchIdentity=state.identity(),state.matchIdentity()
      assert(matchIdentity:sub(1,#saveIdentity)==saveIdentity)
      local bytes=state.capture()
      memory[native.patrolOrders+4*4]=1
      memory[native.patrolFormation+4*4]=1
      memory[native.patrolSpacing+4*4]=14
      memory[native.patrolOrdersFallback]=1
      assert(state.identity()==saveIdentity)
      assert(state.matchIdentity()~=matchIdentity)
      -- A save made before the change still validates and restores.
      state.restore(bytes)
      assert(state.capture()==bytes)
    ''')


def test_detached_group_records_round_trip_and_reject_bad_values():
    state().execute('''
      local record=native.detachedGroups+(3*8+1)*48
      memory[record]=1040;memory[record+4]=24736;memory[record+8]=2
      memory[record+12]=1;memory[record+32]=12;memory[record+36]=1;memory[record+40]=3
      local bytes=state.capture()
      for offset=0,44,4 do memory[record+offset]=0 end
      state.restore(bytes)
      assert(memory[record]==1040 and memory[record+4]==24736 and memory[record+8]==2)
      assert(memory[record+32]==12 and memory[record+36]==1 and state.capture()==bytes)
      memory[record+8]=9
      local bad=state.capture()
      memory[record+8]=2
      assert(not pcall(state.restore,bad))
    ''')


def test_lord_hunt_settings_enter_match_identity_but_not_save_admission():
    state().execute('''
      local saveIdentity,matchIdentity=state.identity(),state.matchIdentity()
      local bytes=state.capture()
      memory[native.lordHuntShare+4*4]=31
      assert(state.identity()==saveIdentity and state.matchIdentity()~=matchIdentity)
      memory[native.lordHuntShare+4*4]=0
      memory[native.lordHuntSiegeFallback]=1
      assert(state.identity()==saveIdentity and state.matchIdentity()~=matchIdentity)
      state.restore(bytes)
      assert(state.capture()==bytes)
    ''')


def test_split_and_screen_settings_enter_match_identity_but_not_save_admission():
    state().execute('''
      local saveIdentity,matchIdentity=state.identity(),state.matchIdentity()
      local bytes=state.capture()
      for _,name in ipairs({'patrolExtraGroups','patrolMinSize','patrolRadius','siegeScreen',
          'siegeScreenForward','siegeScreenExtraGroups','patrolExtraGroupsFallback','siegeScreenFallback',
          'siegeScreenExtraGroupsFallback'}) do
        local address=native[name]+(name:find('Fallback') and 0 or 4*4)
        memory[address]=3
        assert(state.identity()==saveIdentity and state.matchIdentity()~=matchIdentity)
        memory[address]=0
      end
      state.restore(bytes)
      assert(state.capture()==bytes)
    ''')


def test_lord_hunt_module_setting_requires_its_saved_state():
    state().execute('''
      memory[native.configuration+4*352]=0
      assert(not state.callbacks.isRequired())
      memory[native.lordHuntRetargetFallback]=1
      assert(state.callbacks.isRequired())
      memory[native.lordHuntRetargetFallback]=0
      memory[native.lordHuntShare+4*4]=51
      assert(state.callbacks.isRequired())
    ''')


def test_saved_hunt_split_and_census_survive_exactly():
    state().execute('''
      -- AI 2 attacks human 1 whose lord hides with ally 3: hunt in record 0,
      -- melee and ranged split troops in records 1 and 2.
      for index,duty in ipairs({2,3,3}) do
        local group=native.detachedGroups+(2*8+index-1)*48
        memory[group]=40+index;memory[group+4]=900+index;memory[group+8]=duty
      end
      local hunt=native.lordHunts+2*76
      local values={1,7001,3,1,5,40,1,2,3,1,0,6000,0,1,10,0,6050}
      for index,value in ipairs(values) do memory[hunt+(index-1)*4]=value end
      local census=native.lordHuntCensus+2*1544
      memory[census]=20;memory[census+4]=2;memory[census+8]=25;memory[census+12]=12+65536
      memory[native.lordHuntUnits+4]=3
      local bytes=state.capture()
      for index=0,18 do memory[hunt+index*4]=0 end
      memory[census+12]=0;memory[native.lordHuntUnits+4]=0
      state.restore(bytes)
      for index,value in ipairs(values) do assert(memory[hunt+(index-1)*4]==value) end
      assert(memory[census+12]==12+65536 and memory[native.lordHuntUnits+4]==3)
      assert(state.capture()==bytes)
      -- A format-14 save with the package fingerprint loads: each ally record
      -- gains reliefSize 0, each hunt record shelterTick and shelterHost 0,
      -- and a record that left its hiding castle (phase 3) checks the hiding
      -- again. Its routes have 9 records of 9 words per player. Each raid
      -- record's second and third words become 0 and the raid census is
      -- rebuilt from the world. A truncated one is refused.
      memory[hunt+16]=7
      memory[native.raidStates+96]=3;memory[native.raidStates+96+12]=15
      memory[native.raidStates+96+4]=5;memory[native.raidStates+96+8]=1
      bytes=state.capture()
      local first=bytes:find(string.pack('<I4I4I4I4',1,7001,3,1),1,true)-2*76
      local old={'AICTACT\\014',string.rep('a',64),bytes:sub(9,first-1)}
      for player=0,8 do old[#old+1]=bytes:sub(first+player*76,first+player*76+67) end
      local tail=bytes:sub(first+9*76)
      local allies=#tail-require('ally-state').new(native).wordCount*4
      old[#old+1]=tail:sub(1,allies-9*10*40)..string.rep('\\0',9*9*36)
      for player=0,8 do old[#old+1]=tail:sub(allies+player*264+1,allies+player*264+260) end
      old=table.concat(old)
      memory[hunt+16]=0;memory[hunt+68]=5;memory[hunt+72]=3
      exposed={}
      state.restore(old)
      assert(memory[hunt+16]==6 and memory[hunt+68]==0 and memory[hunt+72]==0 and memory[hunt+64]==6050)
      assert(memory[native.raidStates+96+4]==0 and memory[native.raidStates+96+8]==0
        and memory[native.raidStates+96+12]==15)
      local legacy
      for _,call in ipairs(exposed) do if call[1]==native.normalizeRaidCount then legacy=call[2] end end
      assert(legacy==1)
      local ok,err=pcall(state.restore,old:sub(1,100))
      assert(not ok and tostring(err):find('unknown saved policy state format'))
    ''')


def test_bad_lord_hunt_state_is_rejected_before_any_write():
    state().execute('''
      local hunt=native.lordHunts+2*76
      local census=native.lordHuntCensus+2*1544
      local group=native.detachedGroups+(2*8)*48
      memory[group]=41;memory[group+4]=901;memory[group+8]=2
      memory[hunt]=1;memory[hunt+4]=7001;memory[hunt+24]=1
      local good=state.capture()
      local cases={
        {hunt,2},            -- the AI attacks itself
        {hunt+8,9},          -- no such host
        {hunt+28,1},         -- split troops in the hunt's record (duty 2)
        {hunt+36,3},         -- no third hunt wave
        {census+4,385},      -- more candidates than the census holds
        {census+8,0},        -- an empty candidate slot inside the count
      }
      memory[census+4]=1;memory[census+8]=17
      good=state.capture()
      for _,case in ipairs(cases) do
        local saved=memory[case[1]]
        memory[case[1]]=case[2]
        local bad=state.capture()
        memory[case[1]]=saved
        writes=0
        assert(not pcall(state.restore,bad) and writes==0)
      end
      -- No record: every other field must be zero.
      memory[hunt]=0
      local orphan=state.capture()
      memory[hunt]=1
      assert(not pcall(state.restore,orphan))
      state.restore(good)
    ''')


def test_patrol_route_records_round_trip_and_reject_bad_values():
    state().execute('''
      -- Player 2, route 3: uid, target, point, step -1, x, y, tick, leaderX, leaderY, stalls.
      local route=native.patrolRoutes+(2*10+3)*40
      local values={41234,4,11,-1,112,95,70000,108,90,1}
      for index,value in ipairs(values) do memory[route+(index-1)*4]=value end
      local bytes=state.capture()
      for offset=0,36,4 do memory[route+offset]=0 end
      state.restore(bytes)
      for index,value in ipairs(values) do assert(memory[route+(index-1)*4]==value) end
      assert(state.capture()==bytes)
      for _,bad in ipairs({{4,9},{8,16},{12,2},{16,400},{36,3}}) do
        local saved=memory[route+bad[1]]
        memory[route+bad[1]]=bad[2]
        local wrong=state.capture()
        memory[route+bad[1]]=saved
        assert(not pcall(state.restore,wrong))
      end
      -- A free entry must be all zero.
      for offset=0,36,4 do memory[route+offset]=0 end
      memory[route+16]=5
      local stray=state.capture()
      assert(not pcall(state.restore,stray))
    ''')


def test_patrol_records_require_state_and_restore_with_the_feature_off():
    state().execute('''
      memory[native.configuration+4*352]=0
      assert(not state.callbacks.isRequired())
      memory[native.patrolFormationFallback]=3
      assert(state.callbacks.isRequired())
      memory[native.patrolFormationFallback]=0
      memory[native.patrolExtraGroups+4*4]=2
      assert(state.callbacks.isRequired())
      local record=native.detachedGroups+(3*8+1)*48
      memory[record]=1040;memory[record+4]=24736;memory[record+8]=1
      local bytes=state.capture()
      memory[native.patrolExtraGroups+4*4]=0
      for offset=0,44,4 do memory[record+offset]=0 end
      assert(not state.callbacks.isRequired())
      local reader={loadKind='save',exists=function()return true end,get=function()return bytes end}
      state.callbacks:validate(reader)
      state.callbacks:deserialize(reader)
      assert(memory[record]==1040 and memory[record+8]==1)
    ''')
