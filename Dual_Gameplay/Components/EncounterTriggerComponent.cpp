#include "pch.h"
#include "EncounterTriggerComponent.h"
#include "BehaviourTreeComponent.h"
#include "CombatStateMachineComponent.h"
#include "CharacterMovementComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Camera/CinematicMode.h"
#include "../../External/Engine/Camera/LockOnCameraMode.h"
#include "../../External/Engine/Components/RigidBodyComponent.h"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/FactionComponent.h"
#include "../../External/Engine/Components/HealthComponent.h"
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Framework/GameContext.h"
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif

namespace HEIN
{
static void SetGameplayInvincibleState(Actor* owner, const void* lockOwner, bool invincible)
{
	if (!owner) return;
	if (auto* health = owner->GetComponent<HealthComponent>())
	{
		health->SetGameplayInvincible(invincible);
	}
	if (auto* faction = owner->GetComponent<FactionComponent>())
	{
		// Lock targeting with this component's own pointer while dormant so other systems' locks stay untouched
		if (invincible) faction->AddTargetLock(lockOwner);
		else faction->RemoveTargetLock(lockOwner);
	}
}

static bool IsActiveViewerGhost(const GameContext& gameContext)
{
	if (!gameContext.actorManager || gameContext.activeViewerActorID == 0)
	{
		return false;
	}
	Actor* viewer = gameContext.actorManager->GetActor(static_cast<ActorID>(gameContext.activeViewerActorID));
	if (!viewer)
	{
		return false;
	}
	const auto* faction = viewer->GetComponent<FactionComponent>();
	return (faction && !faction->IsTargetable());
}
HEIN::EncounterTriggerComponent::EncounterTriggerComponent(Actor* owner)
	: IComponent(owner)
	, m_enabled(true)
	, m_hasTriggered(false)
	, m_drawDebugRange(true)
	, m_freezeOnTrigger(true)
	, m_triggerVictoryOnDeath(true)
	, m_triggerDistance(70.0f)
	, m_maxDuration(8.5f)
	, m_encounterTimer(0.0f)
	, m_isPlayingCutscene(false)
	, m_cinematicTrackName("Boss_Intro")
	, m_introAnimName("Idle")
{
}

HEIN::EncounterTriggerComponent::~EncounterTriggerComponent()
{
	if (m_owner && !m_owner->IsDestroying())
	{
		if (auto* faction = m_owner->GetComponent<FactionComponent>())
		{
			faction->RemoveTargetLock(this);
		}
	}
}

void HEIN::EncounterTriggerComponent::Start()
{
	// - Hold owner AI paused and invincible at spawn if encounter has not yet triggered
	if (m_enabled && m_freezeOnTrigger && !m_hasTriggered && GetOwner())
	{
		if (auto* bt = GetOwner()->GetComponent<BehaviourTreeComponent>())
		{
			bt->SetPaused(true);
		}
		SetGameplayInvincibleState(GetOwner(), this, true);
	}
}

void HEIN::EncounterTriggerComponent::Update(float deltaTime)
{
	if (m_isPlayingCutscene)
	{
		m_encounterTimer += deltaTime;
		// Play non-looping intro animations (e.g. boss roar) cleanly to the end of the clip, then crossfade once into Idle.
		if (!m_loopIntroAnim && m_introAnimStarted && !m_introAnimFinished && !m_introAnimName.empty() && m_introAnimName != "Idle" && GetOwner())
		{
			if (auto* animator = GetOwner()->GetComponent<AnimatorComponent>())
			{
				const float introDur = animator->GetAnimationDuration(m_introAnimName);
				const float clipTime = animator->GetCurrentAnimationTime();
				const float finishThreshold = std::max(0.05f, introDur - 0.08f);
				if (introDur > 0.05f && (clipTime >= finishThreshold || m_encounterTimer >= introDur + 0.10f))
				{
					m_introAnimFinished = true;
					if (animator->HasAnimation("Idle"))
					{
						animator->CrossfadeAnimation("Idle", 0.22f, false);
					}
				}
			}
		}
	}
}

bool HEIN::EncounterTriggerComponent::CheckAndTrigger(GameContext& gameContext, const DirectX::SimpleMath::Vector3& playerPos)
{
	if (!m_enabled || m_hasTriggered || m_isPlayingCutscene)
	{
		return false;
	}

	if (!GetOwner())
	{
		return false;
	}

	if (IsActiveViewerGhost(gameContext))
	{
		return false;
	}

	auto* transform = GetOwner()->GetComponent<TransformComponent>();
	if (!transform)
	{
		return false;
	}

	// - Evaluate planar horizontal distance between player and encounter actor
	DirectX::SimpleMath::Vector3 diff = playerPos - transform->GetPosition();
	diff.y = 0.0f;
	float distSq = diff.LengthSquared();

	if (distSq <= m_triggerDistance * m_triggerDistance)
	{
		StartEncounter(gameContext);
		return true;
	}

	return false;
}

void HEIN::EncounterTriggerComponent::StartEncounter(GameContext& gameContext)
{
	m_hasTriggered = true;
	m_isPlayingCutscene = true;
	m_encounterTimer = 0.0f;
	m_introAnimStarted = false;
	m_introAnimFinished = false;

	if (m_freezeOnTrigger)
	{
		FreezeEncounterActors(gameContext);
	}

	// - Trigger encounter BGM cue on the owning actor or scene SoundComponent
	if (!m_encounterBgmCue.empty())
	{
		bool playedBgm = false;
		if (GetOwner())
		{
			if (auto* ownerSound = GetOwner()->GetComponent<SoundComponent>())
			{
				playedBgm = ownerSound->PlayCue(m_encounterBgmCue, 1.0f);
			}
		}
		if (!playedBgm && gameContext.actorManager)
		{
			for (const auto& [id, actorPtr] : gameContext.actorManager->GetAllActors())
			{
				if (!actorPtr) continue;
				if (auto* soundComp = actorPtr->GetComponent<SoundComponent>())
				{
					if (soundComp->HasCue(m_encounterBgmCue))
					{
						playedBgm = soundComp->PlayCue(m_encounterBgmCue, 1.0f);
						break;
					}
				}
			}
		}
	}
	// - Switch camera to cinematic mode and trigger track
	if (gameContext.mainCamera)
	{
		gameContext.mainCamera->RequestSwitch(CameraType::Cinematic);
		gameContext.mainCamera->ApplyRequest();

		if (auto* cinematic = dynamic_cast<CinematicMode*>(gameContext.mainCamera->GetCurrentCameraMode()))
		{
			cinematic->PlayTrack(m_cinematicTrackName);
		}
	}
}

void HEIN::EncounterTriggerComponent::EndEncounter(GameContext& gameContext)
{
	m_isPlayingCutscene = false;

	// Restore the player's locomotion driving immediately when control returns (boss wakes after wake delay).
	if (m_freezeOnTrigger && gameContext.actorManager && gameContext.activeViewerActorID != 0)
	{
		if (auto* viewer = gameContext.actorManager->GetActor(static_cast<ActorID>(gameContext.activeViewerActorID)))
		{
			UnfreezeActorFromCinematic(viewer, false, true);
		}
	}

	// - Hold boss AI paused while camera transitions back behind the player
	m_isWakingUp = true;
	m_wakeTimer = 0.0f;
	if (GetOwner())
	{
		if (auto* bt = GetOwner()->GetComponent<BehaviourTreeComponent>())
		{
			bt->SetPaused(true);
		}
	}

	// - Transition to LockOn camera focused on encounter actor, or fallback to spring mode
	if (gameContext.mainCamera)
	{
		const bool isPlayerGhost = IsActiveViewerGhost(gameContext);

		if (m_enableLockOnOnEnd && GetOwner() && !isPlayerGhost)
		{
			gameContext.mainCamera->RequestSwitch(CameraType::LockOn);
			gameContext.mainCamera->ApplyRequest();

			if (auto* lockOn = dynamic_cast<LockOnCameraMode*>(gameContext.mainCamera->GetCurrentCameraMode()))
			{
				lockOn->SetTargetID(GetOwner()->GetID());
			}
		}
		else
		{
			gameContext.mainCamera->RequestSwitch(CameraType::Spring);
		}
		gameContext.mainCamera->UpdateMouseMode();
	}
}

void HEIN::EncounterTriggerComponent::SkipCutscene(GameContext& gameContext)
{
	if (m_isPlayingCutscene)
	{
		if (gameContext.mainCamera)
		{
			if (auto* cinematic = dynamic_cast<CinematicMode*>(gameContext.mainCamera->GetCurrentCameraMode()))
			{
				cinematic->Skip();
			}
		}

		EndEncounter(gameContext);
	}
}

void HEIN::EncounterTriggerComponent::UpdateEncounter(float deltaTime, GameContext& gameContext)
{
	if (m_isWakingUp)
	{
		m_wakeTimer += deltaTime;

		bool cameraBlending = false;
		if (gameContext.mainCamera != nullptr)
		{
			cameraBlending = gameContext.mainCamera->IsBlending();
		}

		// - Hold boss AI paused until camera blend completes and wake timer elapses
		if (!cameraBlending && m_wakeTimer >= m_aiWakeDelay)
		{
			m_isWakingUp = false;

			if (m_freezeOnTrigger)
			{
				UnfreezeEncounterActors(gameContext);
			}
		}
		else
		{
			if (m_freezeOnTrigger && GetOwner())
			{
				if (auto* bt = GetOwner()->GetComponent<BehaviourTreeComponent>())
				{
					bt->SetPaused(true);
				}
				SetGameplayInvincibleState(GetOwner(), this, true);
			}
		}
	}
}

void HEIN::EncounterTriggerComponent::ResetEncounter()
{
	if (m_hasTriggered && !m_encounterBgmCue.empty())
	{
		if (AudioSystem* audio = AudioSystem::GetInstance())
		{
			audio->StopBGM(0.35f);
		}
	}

	m_hasTriggered = false;
	m_isPlayingCutscene = false;
	m_isWakingUp = false;
	m_wakeTimer = 0.0f;
	m_encounterTimer = 0.0f;
	m_introAnimStarted = false;
	m_introAnimFinished = false;

	if (m_enabled && m_freezeOnTrigger && GetOwner())
	{
		if (auto* bt = GetOwner()->GetComponent<BehaviourTreeComponent>())
		{
			bt->SetPaused(true);
		}
		SetGameplayInvincibleState(GetOwner(), this, true);
	}
	else if (GetOwner())
	{
		SetGameplayInvincibleState(GetOwner(), this, false);
	}
}

void HEIN::EncounterTriggerComponent::FreezeActorForCinematic(
	Actor* actor,
	bool pauseAI,
	const std::string& introAnim,
	const std::string& btNodeLabel,
	bool loopIntroAnim
)
{
	if (!actor) return;

	if (pauseAI)
	{
		if (auto* bt = actor->GetComponent<BehaviourTreeComponent>())
		{
			bt->SetPaused(true);
		}
	}

	if (auto* bb = actor->GetComponent<CombatBlackBoard>())
	{
		bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
		bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
		bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
		if (pauseAI)
		{
			bb->isAttacking = false;
			bb->activeNodeName = btNodeLabel;
		}
	}
	if (pauseAI)
	{
		if (auto* faction = actor->GetComponent<FactionComponent>())
		{
			faction->SetLockedOn(false);
		}
	}

	if (auto* rb = actor->GetComponent<RigidBodyComponent>())
	{
		rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
	}

	if (auto* cm = actor->GetComponent<CharacterMovementComponent>())
	{
		cm->ClearImpulse();
	}

	if (auto* combat = actor->GetComponent<CombatStateMachineComponent>())
	{
		if (combat->GetCurrentStateName() != "Idle")
		{
			combat->ChangeState("Idle", 0.1f);
			// Apply immediately so Idle::OnEnter never overwrites the one-shot intro clip on the next frame.
			combat->ApplyPendingState();
		}
	}

	if (!introAnim.empty())
	{
		if (auto* animator = actor->GetComponent<AnimatorComponent>())
		{
			animator->SetLocomotionDriven(false);
			if (animator->HasAnimation(introAnim))
			{
				// Use CrossfadeAnimation for both looping and one-shot clips so per-frame freezes never reset the inertializer.
				if (loopIntroAnim)
				{
					animator->CrossfadeAnimation(introAnim, 0.14f, false);
				}
				else
				{
					animator->CrossfadeAnimation(introAnim, 0.10f, true);
				}
			}
		}
	}
}

void HEIN::EncounterTriggerComponent::UnfreezeActorFromCinematic(
	Actor* actor,
	bool resumeAI,
	bool resetToIdleAnim
)
{
	if (!actor) return;

	if (resumeAI)
	{
		if (auto* bt = actor->GetComponent<BehaviourTreeComponent>())
		{
			bt->SetPaused(false);
		}
	}

	if (resetToIdleAnim)
	{
		if (auto* animator = actor->GetComponent<AnimatorComponent>())
		{
			if (animator->HasAnimation("Idle"))
			{
				animator->ChangeAnimation("Idle");
			}
			animator->SetLocomotionDriven(true);
		}
	}
}

void HEIN::EncounterTriggerComponent::DrawDebugTriggerVolume(
	GameContext& gameContext,
	const DirectX::SimpleMath::Vector3& center,
	float triggerDistance,
	bool drawLockOnRing,
	float lockOnDistance
)
{
	if (gameContext.debugCollisionRenderer == nullptr) return;

	// - Draw Cyan 3D wireframe bounding sphere around trigger anchor
	DirectX::BoundingSphere sphere(center, triggerDistance);
	DirectX::XMVECTORF32 cyanColor = { 0.0f, 0.85f, 1.0f, 0.85f };
	gameContext.debugCollisionRenderer->QueueSphere(sphere, cyanColor);

	// - Draw Yellow ground-level circular ring on arena floor (64 segments)
	const int segments = 64;
	DirectX::XMVECTORF32 yellowColor = { 1.0f, 0.9f, 0.15f, 0.95f };
	float groundY = center.y + 0.15f;

	for (int i = 0; i < segments; ++i)
	{
		float angle1 = (DirectX::XM_2PI / segments) * static_cast<float>(i);
		float angle2 = (DirectX::XM_2PI / segments) * static_cast<float>(i + 1);

		DirectX::SimpleMath::Vector3 p1 = center + DirectX::SimpleMath::Vector3(cosf(angle1) * triggerDistance, 0.0f, sinf(angle1) * triggerDistance);
		DirectX::SimpleMath::Vector3 p2 = center + DirectX::SimpleMath::Vector3(cosf(angle2) * triggerDistance, 0.0f, sinf(angle2) * triggerDistance);
		p1.y = groundY;
		p2.y = groundY;

		gameContext.debugCollisionRenderer->QueueLine(p1, p2, yellowColor);
	}

	// - Draw optional Lime-Green ground-level ring for Lock-On auto switch distance (64 segments)
	if (drawLockOnRing && lockOnDistance > 0.0f)
	{
		DirectX::XMVECTORF32 lockOnRingColor = { 0.2f, 1.0f, 0.4f, 0.9f };
		float lockGroundY = center.y + 0.10f;
		for (int i = 0; i < segments; ++i)
		{
			float angle1 = (DirectX::XM_2PI / segments) * static_cast<float>(i);
			float angle2 = (DirectX::XM_2PI / segments) * static_cast<float>(i + 1);

			DirectX::SimpleMath::Vector3 p1 = center + DirectX::SimpleMath::Vector3(cosf(angle1) * lockOnDistance, 0.0f, sinf(angle1) * lockOnDistance);
			DirectX::SimpleMath::Vector3 p2 = center + DirectX::SimpleMath::Vector3(cosf(angle2) * lockOnDistance, 0.0f, sinf(angle2) * lockOnDistance);
			p1.y = lockGroundY;
			p2.y = lockGroundY;

			gameContext.debugCollisionRenderer->QueueLine(p1, p2, lockOnRingColor);
		}
	}

	// - Draw 4 cardinal tick markers (North, South, East, West)
	const float tickLen = 1.5f;
	DirectX::XMVECTORF32 tickColor = { 1.0f, 0.6f, 0.1f, 0.95f };
	DirectX::SimpleMath::Vector3 directions[4] = {
		DirectX::SimpleMath::Vector3(1.0f, 0.0f, 0.0f),
		DirectX::SimpleMath::Vector3(-1.0f, 0.0f, 0.0f),
		DirectX::SimpleMath::Vector3(0.0f, 0.0f, 1.0f),
		DirectX::SimpleMath::Vector3(0.0f, 0.0f, -1.0f)
	};
	for (int d = 0; d < 4; ++d)
	{
		DirectX::SimpleMath::Vector3 tickStart = center + directions[d] * (triggerDistance - tickLen);
		DirectX::SimpleMath::Vector3 tickEnd = center + directions[d] * (triggerDistance + tickLen);
		tickStart.y = groundY;
		tickEnd.y = groundY;
		gameContext.debugCollisionRenderer->QueueLine(tickStart, tickEnd, tickColor);
	}
}

void HEIN::EncounterTriggerComponent::FreezeEncounterActors(GameContext& gameContext)
{
	// Trigger the intro animation only once at cutscene start; subsequent per-frame freezes keep motion locked without re-looping the intro clip.
	if (GetOwner())
	{
		std::string animToApply = "";
		bool loopFlag = true;
		if (!m_introAnimStarted)
		{
			m_introAnimStarted = true;
			animToApply = m_introAnimName;
			loopFlag = m_loopIntroAnim || (m_introAnimName == "Idle");
		}
		FreezeActorForCinematic(GetOwner(), true, animToApply, "Cinematic (Paused)", loopFlag);
		SetGameplayInvincibleState(GetOwner(), this, true);
	}

	// - Freeze active viewer movement, clear input intent, and hold idle stance
	if (gameContext.actorManager && gameContext.activeViewerActorID != 0)
	{
		if (auto* viewer = gameContext.actorManager->GetActor(static_cast<ActorID>(gameContext.activeViewerActorID)))
		{
			FreezeActorForCinematic(viewer, false, "Idle", "Cinematic (Paused)", true);
		}
	}
}

void HEIN::EncounterTriggerComponent::UnfreezeEncounterActors(GameContext& gameContext)
{
	// - Unpause local encounter actor AI
	if (GetOwner())
	{
		UnfreezeActorFromCinematic(GetOwner(), true, true);
		SetGameplayInvincibleState(GetOwner(), this, false);
	}

	// Restore viewer locomotion driving that FreezeEncounterActors disabled for the cutscene.
	if (gameContext.actorManager && gameContext.activeViewerActorID != 0)
	{
		if (auto* viewer = gameContext.actorManager->GetActor(static_cast<ActorID>(gameContext.activeViewerActorID)))
		{
			UnfreezeActorFromCinematic(viewer, false, true);
		}
	}
}

void HEIN::EncounterTriggerComponent::Draw(
	GameContext& gameContext,
	const DirectX::SimpleMath::Matrix& /*world*/,
	const DirectX::SimpleMath::Matrix& /*view*/,
	const DirectX::SimpleMath::Matrix& /*proj*/
)
{
	if (!m_drawDebugRange) return;
	if (gameContext.debugCollisionRenderer == nullptr) return;

	if (!GetOwner()) return;
	auto* transform = GetOwner()->GetComponent<TransformComponent>();
	if (!transform) return;

	DrawDebugTriggerVolume(
		gameContext,
		transform->GetPosition(),
		m_triggerDistance,
		m_enableProximityLockOn,
		m_lockOnDistance
	);
}

#if HEIN_WITH_EDITOR
void HEIN::EncounterTriggerComponent::OnInspectorGUI(GameContext& gameContext)
{
	if (ImGui::CollapsingHeader("Encounter Trigger Component", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::Checkbox("Enable Encounter Trigger", &m_enabled);
		ImGui::Checkbox("Draw Debug Range", &m_drawDebugRange);
		ImGui::Checkbox("Freeze Actors on Trigger", &m_freezeOnTrigger);
		ImGui::Checkbox("Trigger Victory on Death", &m_triggerVictoryOnDeath);

		ImGui::Checkbox("Switch to Lock-On at Cutscene End", &m_enableLockOnOnEnd);
		ImGui::Checkbox("Auto Lock-On on Proximity", &m_enableProximityLockOn);
		ImGui::DragFloat("Lock-On Proximity Distance (m)", &m_lockOnDistance, 0.5f, 2.0f, 1000.0f, "%.1f m");
		ImGui::DragFloat("Trigger Distance (m)", &m_triggerDistance, 0.5f, 2.0f, 1000.0f, "%.1f m");
		ImGui::DragFloat("AI Post-Cutscene Wake Delay (s)", &m_aiWakeDelay, 0.1f, 0.0f, 5.0f, "%.1f s");
		ImGui::DragFloat("Max Cutscene Duration (s)", &m_maxDuration, 0.1f, 1.0f, 30.0f, "%.1f s");

		char trackBuffer[64];
		strcpy_s(trackBuffer, m_cinematicTrackName.c_str());
		if (ImGui::InputText("Cinematic Track Name", trackBuffer, sizeof(trackBuffer)))
		{
			m_cinematicTrackName = trackBuffer;
		}

char animBuffer[64];
strcpy_s(animBuffer, m_introAnimName.c_str());
if (ImGui::InputText("Intro Anim Name", animBuffer, sizeof(animBuffer)))
{
	m_introAnimName = animBuffer;
}
ImGui::Checkbox("Loop Intro Anim", &m_loopIntroAnim);

char bgmBuffer[64];
strcpy_s(bgmBuffer, m_encounterBgmCue.c_str());
if (ImGui::InputText("Encounter BGM Cue", bgmBuffer, sizeof(bgmBuffer)))
{
	m_encounterBgmCue = bgmBuffer;
}

ImGui::Separator();
ImGui::Text("Status: Triggered = %s | Playing = %s (%.1fs)",
	m_hasTriggered ? "YES" : "NO",
	m_isPlayingCutscene ? "YES" : "NO",
	m_encounterTimer);

if (ImGui::Button("Trigger Cutscene Now"))
{
	StartEncounter(gameContext);
}

ImGui::SameLine();
if (ImGui::Button("Skip Cutscene"))
{
	SkipCutscene(gameContext);
}

ImGui::SameLine();
if (ImGui::Button("Reset Trigger"))
{
	ResetEncounter();
}
	}
}
#else
void HEIN::EncounterTriggerComponent::OnInspectorGUI(GameContext& /*gameContext*/) {}
#endif

nlohmann::json HEIN::EncounterTriggerComponent::Serialize()
{
	nlohmann::json data = IComponent::Serialize();
	data["Enabled"] = m_enabled;
	data["HasTriggered"] = m_hasTriggered;
	data["DrawDebugRange"] = m_drawDebugRange;
	data["FreezeOnTrigger"] = m_freezeOnTrigger;
	data["TriggerVictoryOnDeath"] = m_triggerVictoryOnDeath;
	data["TriggerDistance"] = m_triggerDistance;
	data["MaxDuration"] = m_maxDuration;
	data["CinematicTrackName"] = m_cinematicTrackName;
	data["IntroAnimName"] = m_introAnimName;
	data["LoopIntroAnim"] = m_loopIntroAnim;
	data["EncounterBgmCue"] = m_encounterBgmCue;
	data["EnableLockOnOnEnd"] = m_enableLockOnOnEnd;
	data["EnableProximityLockOn"] = m_enableProximityLockOn;
	data["LockOnDistance"] = m_lockOnDistance;
	data["AIWakeDelay"] = m_aiWakeDelay;
	return data;
}

void HEIN::EncounterTriggerComponent::Deserialize(const nlohmann::json& data)
{
	IComponent::Deserialize(data);

	if (data.contains("Enabled") && data["Enabled"].is_boolean())
		m_enabled = data["Enabled"].get<bool>();

	if (data.contains("HasTriggered") && data["HasTriggered"].is_boolean())
		m_hasTriggered = data["HasTriggered"].get<bool>();

	if (data.contains("DrawDebugRange") && data["DrawDebugRange"].is_boolean())
		m_drawDebugRange = data["DrawDebugRange"].get<bool>();

	if (data.contains("FreezeOnTrigger") && data["FreezeOnTrigger"].is_boolean())
		m_freezeOnTrigger = data["FreezeOnTrigger"].get<bool>();

	if (data.contains("TriggerVictoryOnDeath") && data["TriggerVictoryOnDeath"].is_boolean())
		m_triggerVictoryOnDeath = data["TriggerVictoryOnDeath"].get<bool>();

	if (data.contains("TriggerDistance") && data["TriggerDistance"].is_number())
		m_triggerDistance = data["TriggerDistance"].get<float>();

	if (data.contains("MaxDuration") && data["MaxDuration"].is_number())
		m_maxDuration = data["MaxDuration"].get<float>();

	if (data.contains("CinematicTrackName") && data["CinematicTrackName"].is_string())
		m_cinematicTrackName = data["CinematicTrackName"].get<std::string>();

	if (data.contains("IntroAnimName") && data["IntroAnimName"].is_string())
		m_introAnimName = data["IntroAnimName"].get<std::string>();

	if (data.contains("LoopIntroAnim") && data["LoopIntroAnim"].is_boolean())
		m_loopIntroAnim = data["LoopIntroAnim"].get<bool>();

	if (data.contains("EncounterBgmCue") && data["EncounterBgmCue"].is_string())
		m_encounterBgmCue = data["EncounterBgmCue"].get<std::string>();

	if (data.contains("EnableLockOnOnEnd") && data["EnableLockOnOnEnd"].is_boolean())
		m_enableLockOnOnEnd = data["EnableLockOnOnEnd"].get<bool>();

	if (data.contains("EnableProximityLockOn") && data["EnableProximityLockOn"].is_boolean())
		m_enableProximityLockOn = data["EnableProximityLockOn"].get<bool>();

	if (data.contains("LockOnDistance") && data["LockOnDistance"].is_number())
		m_lockOnDistance = data["LockOnDistance"].get<float>();
	if (data.contains("AIWakeDelay") && data["AIWakeDelay"].is_number())
		m_aiWakeDelay = data["AIWakeDelay"].get<float>();
}
} // namespace HEIN
