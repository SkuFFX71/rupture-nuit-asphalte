-- Physique de la voiture du joueur (voiture « à rayons ») :
-- chaque roue lance un rayon vers le sol ; on applique ressort + amortisseur,
-- adhérence latérale, moteur et freins sous forme d'impulsions sur le châssis.
-- Le client du conducteur possède la physique de sa voiture (SetNetworkOwner côté serveur).
--
-- Entrées : celles du siège de conduite (ZQSD / flèches, gâchettes de la manette, joystick tactile).
-- Frein à main : Maj gauche, bouton X de la manette, ou le bouton tactile de l'interface.

local Players = game:GetService("Players")
local ReplicatedStorage = game:GetService("ReplicatedStorage")
local RunService = game:GetService("RunService")
local UserInputService = game:GetService("UserInputService")

local player = Players.LocalPlayer
local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))
local ClientState = require(shared:WaitForChild("ClientState"))

local D = Config.Driving
local UP = Vector3.new(0, 1, 0)

local car, chassis, seat = nil, nil, nil
local setupCharacter = nil
local wheels = {}
local steer = 0
local rayParams = RaycastParams.new()
rayParams.FilterType = Enum.RaycastFilterType.Exclude

local function currentCar()
	local character = player.Character
	local humanoid = character and character:FindFirstChildOfClass("Humanoid")
	local seatPart = humanoid and humanoid.SeatPart
	if seatPart and seatPart:IsA("VehicleSeat") then
		local model = seatPart.Parent
		if model and model:IsA("Model") and model:GetAttribute("Owner") == player.UserId and model.PrimaryPart then
			return model, seatPart
		end
	end
	return nil, nil
end

local function setup(model, seatPart)
	car, seat = model, seatPart
	setupCharacter = player.Character
	wheels = {}
	steer = 0
	if not model then
		chassis = nil
		return
	end
	chassis = model.PrimaryPart
	for _, child in ipairs(model:GetChildren()) do
		local weld = child:FindFirstChild("Suspension")
		if child:IsA("BasePart") and weld and weld:IsA("Weld") then
			table.insert(wheels, {
				part = child,
				weld = weld,
				offset = child:GetAttribute("Offset"),
				front = child:GetAttribute("Front"),
				spin = 0,
			})
		end
	end
	rayParams.FilterDescendantsInstances = { model, player.Character }
	ClientState.carName = model:GetAttribute("CarName") or ""
end

local function handbrakeDown()
	if ClientState.handbrake then
		return true
	end
	if UserInputService:IsKeyDown(Enum.KeyCode.LeftShift) or UserInputService:IsKeyDown(Enum.KeyCode.RightShift) then
		return true
	end
	local ok, down = pcall(function()
		return UserInputService:IsGamepadButtonDown(Enum.UserInputType.Gamepad1, Enum.KeyCode.ButtonX)
	end)
	return ok and down
end

RunService.Heartbeat:Connect(function(rawDt)
	local model, seatPart = currentCar()
	if model ~= car or (model and player.Character ~= setupCharacter) then
		setup(model, seatPart)
	end
	if not car or not chassis or not chassis.Parent then
		ClientState.inCar = false
		ClientState.speedKmh = 0
		return
	end
	ClientState.inCar = true
	if chassis.Anchored then
		ClientState.speedKmh = 0
		return -- compte à rebours d'une épreuve
	end

	local dt = math.min(rawDt, 1 / 30)
	local cf = chassis.CFrame
	local up, fwd = cf.UpVector, cf.LookVector
	local mass = chassis.AssemblyMass
	local g = workspace.Gravity
	local vel = chassis.AssemblyLinearVelocity
	local fSpeed = vel:Dot(fwd)
	ClientState.speedKmh = vel.Magnitude * Config.KMH_PER_STUD

	local topSpeed = car:GetAttribute("TopSpeed") or 140
	local accel = car:GetAttribute("Accel") or 30
	local grip = car:GetAttribute("Grip") or 1
	local radius = car:GetAttribute("WheelRadius") or 1.5
	local rest = car:GetAttribute("SuspensionRest") or 1
	local rayLength = rest + radius

	local throttle = seat.ThrottleFloat
	local steerInput = seat.SteerFloat
	local handbrake = handbrakeDown()

	-- Direction : braquage réduit avec la vitesse, lissé
	local speedRatio = math.clamp(math.abs(fSpeed) / topSpeed, 0, 1)
	local maxSteer = math.rad(D.maxSteerDeg + (D.minSteerDeg - D.maxSteerDeg) * speedRatio)
	steer += (steerInput * maxSteer - steer) * math.min(1, dt * 8)

	-- Ressort réglé pour ~0,55 stud d'enfoncement au repos
	local wheelMass = mass / 4
	local k = wheelMass * g / 0.55
	local c = 2 * 0.55 * math.sqrt(k * wheelMass)

	local grounded = 0
	for _, w in ipairs(wheels) do
		local origin = cf:PointToWorldSpace(w.offset)
		local hit = workspace:Raycast(origin, -up * rayLength, rayParams)
		local suspension = rest
		local wheelFwd = fwd
		if w.front then
			wheelFwd = CFrame.fromAxisAngle(up, -steer):VectorToWorldSpace(fwd)
		end
		local wheelRight = wheelFwd:Cross(up)

		if hit then
			grounded += 1
			suspension = math.max(0, hit.Distance - radius)
			local compression = rayLength - hit.Distance
			local pointVel = chassis:GetVelocityAtPosition(origin)
			local spring = math.max(0, k * compression - c * pointVel:Dot(up))
			chassis:ApplyImpulseAtPosition(up * spring * dt, origin)

			-- Adhérence latérale, limitée par la charge de la roue
			local tireGrip = grip
			if handbrake and not w.front then
				tireGrip *= D.handbrakeRearGrip
			end
			local lateral = pointVel:Dot(wheelRight)
			local wanted = -lateral * wheelMass * 0.6
			local limit = tireGrip * 1.25 * spring * dt
			local impulse = math.clamp(wanted, -limit, limit)
			chassis:ApplyImpulseAtPosition(wheelRight * impulse, origin + up * 0.6)
		end

		-- Roue visuelle : suspension, braquage, rotation
		w.spin -= fSpeed * dt / radius
		local yaw = w.front and -steer or 0
		w.weld.C0 = CFrame.new(w.offset - Vector3.new(0, suspension, 0)) * CFrame.Angles(0, yaw, 0) * CFrame.Angles(w.spin, 0, 0)
	end

	if grounded > 0 then
		local onGround = grounded / 4
		local force = 0
		if handbrake then
			force = -math.sign(fSpeed) * math.min(math.abs(fSpeed) / dt, D.brakeDecel * 0.5)
		elseif throttle > 0.05 then
			if fSpeed < -2 then
				force = D.brakeDecel
			else
				local ratio = math.clamp(fSpeed / topSpeed, 0, 1)
				force = accel * (1 - ratio * ratio) * throttle
			end
		elseif throttle < -0.05 then
			if fSpeed > 2 then
				force = -D.brakeDecel * -throttle
			elseif fSpeed > -D.reverseSpeed then
				force = -accel * 0.6 * -throttle
			end
		else
			force = -math.sign(fSpeed) * math.min(math.abs(fSpeed) / dt, D.coastDecel)
		end
		local flatFwd = (fwd - up * fwd:Dot(up)).Unit
		chassis:ApplyImpulse(flatFwd * force * mass * dt * onGround)

		-- Appui aérodynamique léger pour rester collé à la route à haute vitesse
		chassis:ApplyImpulse(-up * mass * 30 * speedRatio * dt)
	else
		-- En l'air : on amortit les rotations pour retomber sur les roues
		local ang = chassis.AssemblyAngularVelocity
		chassis.AssemblyAngularVelocity = ang * (1 - math.min(1, dt * 1.5))
	end
end)
