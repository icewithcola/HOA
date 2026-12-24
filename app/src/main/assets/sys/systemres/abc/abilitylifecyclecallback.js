class AbilityLifecycleCallback {
    constructor() { }
    onAbilityWillCreate(ability) { }
    onWindowStageWillCreate(ability, windowStage) { }
    onWindowStageCreate(ability, windowStage) { }
    onWindowStageWillDestroy(ability, windowStage) { }
    onWindowStageDestroy(ability, windowStage) { }
    onWindowStageWillRestore(ability, windowStage) { }
    onWindowStageRestore(ability, windowStage) { }
    onAbilityWillDestroy(ability) { }
    onAbilityDestroy(ability) { }
    onAbilityWillForeground(ability) { }
    onAbilityForeground(ability) { }
    onAbilityWillBackground(ability) { }
    onAbilityBackground(ability) { }
    onAbilityWillContinue(ability) { }
    onAbilityContinue(ability) { }
    onAbilityWillSaveState(ability) { }
    onAbilitySaveState(ability) { }
    onNewWant(ability, want) { }
}
export default AbilityLifecycleCallback;
