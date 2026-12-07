local runService = game:GetService("RunService")
local input = game:GetService("UserInputService")
local players = game:GetService("Players")
local camera = workspace.CurrentCamera

local player = players.LocalPlayer
local character = player.Character
local humanoid = character.Humanoid
local rootPart = character.HumanoidRootPart

local mouseSensitivity = 0.003
local maxPitch = math.rad(89)
local eyeOffset = Vector3.new(0, 0.7, 0)
local lookDistance = 10
local yaw = 0
local pitch = 0

runService.Heartbeat:Connect(function(deltaTime)
    if camera == nil then
        return
    end

    local mouseDelta = input:GetMouseDelta()
    yaw = yaw - mouseDelta.x * mouseSensitivity
    pitch = math.clamp(pitch - mouseDelta.y * mouseSensitivity, -maxPitch, maxPitch)

    local sinYaw = math.sin(yaw)
    local cosYaw = math.cos(yaw)
    local cosPitch = math.cos(pitch)
    local forwardX = cosPitch * sinYaw
    local forwardY = math.sin(pitch)
    local forwardZ = cosPitch * cosYaw

    local forwardInput =
        (input:IsKeyDown(Enum.KeyCode.W) and 1 or 0)
        - (input:IsKeyDown(Enum.KeyCode.S) and 1 or 0)
    local leftInput =
        (input:IsKeyDown(Enum.KeyCode.A) and 1 or 0)
        - (input:IsKeyDown(Enum.KeyCode.D) and 1 or 0)

    humanoid:Move(Vector3.new(
        sinYaw * forwardInput + cosYaw * leftInput,
        0,
        cosYaw * forwardInput - sinYaw * leftInput
    ))
    humanoid.Jump = input:IsKeyDown(Enum.KeyCode.Space)

    local eye = rootPart.Position + eyeOffset
    camera.Position = eye
    camera.Target = Vector3.new(
        eye.x + forwardX * lookDistance,
        eye.y + forwardY * lookDistance,
        eye.z + forwardZ * lookDistance
    )
end)
