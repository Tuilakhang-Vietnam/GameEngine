local runService = game:GetService("RunService")
local input = game:GetService("UserInputService")
local gun = game:GetService("Weapon")
local viewModel = game:GetService("ViewModel")
local animator = gun.Animator

viewModel.PositionOffset = Vector3.new(0, -1.548, -0.16)
viewModel.RotationOffset = Vector3.new(0, 90, 0)
viewModel.Camera.FieldOfView = 55

local capacity = 30
local fireRate = 0.1
local state = "Drawing"
local magazine = capacity
local reserve = 120
local cooldown = 0
local reloadAfterDraw = false
local reloadRequested = false
local currentTrack = nil

local function loadAnimation(name)
    local animation = Instance.new("Animation")
    animation.Name = name
    return animator:LoadAnimation(animation)
end

local tracks = {
    Draw = loadAnimation("Draw"),
    Reload = loadAnimation("Reload"),
    Fire = loadAnimation("Fire"),
    Reload_Empty = loadAnimation("Reload_Empty"),
    Holster = loadAnimation("Holster"),
    Idle = loadAnimation("Idle"),
}

local function syncState()
    gun.MagazineAmmo = magazine
    gun.ReserveAmmo = reserve
    gun.HudVisible = state == "Ready" or state == "Firing" or state == "Reloading"
    viewModel.Visible = state ~= "Holstered"
end

local function play(name, looped)
    currentTrack = tracks[name]
    if currentTrack == nil then
        return false
    end
    currentTrack.Looped = looped == true
    return currentTrack:Play()
end

local function animationFinished()
    return currentTrack == nil or not currentTrack.IsPlaying
end

local function startReload()
    reloadRequested = false
    if magazine >= capacity or reserve <= 0 then
        return
    end

    if state == "Holstered" then
        if play("Draw", false) then
            reloadAfterDraw = true
            state = "Drawing"
        end
        return
    end

    local animation = magazine == 0 and "Reload_Empty" or "Reload"
    if play(animation, false) then
        state = "Reloading"
    end
end

local function fireShot()
    if magazine <= 0 or not play("Fire", false) then
        return
    end

    magazine -= 1
    cooldown = fireRate
    state = "Firing"
end

play("Draw", false)
syncState()

runService.Heartbeat:Connect(function(deltaTime)
    local frameTime = math.clamp(deltaTime, 0, 0.1)
    cooldown = math.max(0, cooldown - frameTime)

    if state == "Drawing" then
        if animationFinished() then
            if reloadAfterDraw then
                reloadAfterDraw = false
                startReload()
            else
                play("Idle", true)
                state = "Ready"
            end
        end
    elseif state == "Firing" then
        if input:IsKeyPressed(Enum.KeyCode.R) and magazine < capacity and reserve > 0 then
            reloadRequested = true
        end

        if reloadRequested then
            if animationFinished() then
                reloadRequested = false
                startReload()
            end
        elseif magazine == 0 then
            if animationFinished() and play("Holster", false) then
                state = "Holstering"
            end
        elseif input:IsMouseButtonDown(Enum.UserInputType.MouseButton1) and cooldown <= 0 then
            fireShot()
        elseif animationFinished() then
            play("Idle", true)
            state = "Ready"
        end
    elseif state == "Reloading" then
        if animationFinished() then
            local roundsLoaded = math.min(capacity - magazine, reserve)
            magazine += roundsLoaded
            reserve -= roundsLoaded
            play("Idle", true)
            state = "Ready"
        end
    elseif state == "Holstering" then
        if input:IsKeyPressed(Enum.KeyCode.R) and magazine < capacity and reserve > 0 then
            reloadRequested = true
        end

        if animationFinished() then
            state = "Holstered"
            if reloadRequested then
                reloadRequested = false
                startReload()
            end
        end
    elseif state == "Ready" or state == "Holstered" then
        if input:IsKeyPressed(Enum.KeyCode.R) then
            startReload()
        elseif state == "Ready"
            and input:IsMouseButtonDown(Enum.UserInputType.MouseButton1)
            and magazine > 0
            and cooldown <= 0
        then
            fireShot()
        end
    end

    syncState()
end)
