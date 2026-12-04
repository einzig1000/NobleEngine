#pragma once
#include <optional>
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/Character/ItemInventory/ItemInventory.h>
#include <GameObjects/Character/HaveItem/HaveItem.h>

class MapManager;
class UIManager;
class Block;
class EventBus;

class ICharacter
{
private:

	MapManager* mapManager_ = nullptr;

	ItemInventory inventory_;	// 所持アイテム管理
	HaveItem haveItem_;	// 手に持ってるアイテムの描画

	Ray viewRay_;				// 視線レイ
	float maxDistance = 6.0f;	// 視線範囲
	RayHitResult target_;		// ターゲットにしているブロック
	RayHitResult preTarget_;	// 前フレームでターゲットにしていたブロック

	AABB aabb_;					// 当たり判定
	bool isGrounded_ = false;	// 接地判定

public:
	virtual ~ICharacter() = default;

	virtual void Initialize() = 0;
	virtual void SetMapManager(MapManager* mapManager) { mapManager_ = mapManager; }
	virtual void Update(int32_t cameraID) = 0;
	virtual void Draw(int32_t renderTextureID) = 0;
	virtual void UpdateHaveItem(int32_t cameraID);			// 手に持っているアイテムの更新
	virtual void DrawHaveItem(int32_t renderTextureID);		// 手に持っているアイテムを描画
	virtual void DrawImGui() = 0;

	virtual void SetID(int32_t id) { characterID_ = id; }
	virtual int32_t GetID() const { return characterID_; }

	virtual void TakeDamage(float damage);

	virtual void SetEventBus(EventBus* eventBus) { eventBus_ = eventBus; }

	// 接地判定
	bool IsGrounded() const { return isGrounded_; }
	// 移動
	virtual void Move(const Vector3& direction, float speed);
	// ジャンプ
	virtual void Jump();
	// マップ情報を見て適切に移動を適用する
	virtual void ApplyMove();
	// 衝突判定用AABBをセット
	virtual void SetBoundingBox(const AABB& aabb) { aabb_ = aabb; }



	// ブロック設置
	virtual void SetBlock(BlockID id);
	// ブロック範囲破壊
	virtual void DestroyBlockInAABB(const AABB& aabb, float power);
	virtual void DestroyBlockInOBB(const OBB& obb, float power);
	virtual void DestroyBlockInSphere(const Sphere& sphere, float power);
	// マップに自身を登録
	virtual void RegisterToMap();

	// 見ているブロックをtargetBlock_にセットする
	virtual void SetTargetBlock();

	virtual void ComputeViewRay(int32_t cameraID);

	// 視線上にあるブロックを取得。target_/SetTargetBlockはGetFirstHitByRayが未実装のため常にNoneになる
	virtual std::optional<LookAtBlock> GetLookedAtBlock() const;
	// 指定ブロックのワールドAABBを取得
	virtual AABB GetBlockWorldAABB(const Vector3int& chunkIndex, const Vector3int& localIndex) const;
	// インベントリの読み取り専用参照
	virtual const ItemInventory* GetInventory() const { return &inventory_; }
	// アイテム獲得
	virtual void AddItem(ItemID id, uint32_t count) { inventory_.AddItem(id, count); }
	// 指定スロットの中身を置き換える
	virtual void ReplaceItem(int32_t index, ItemID id, uint32_t count) { inventory_.ReplaceItem(index, id, count); }
	// 持っている数
	virtual uint32_t CountItem(ItemID id) const { return inventory_.CountItem(id); }
	// アイテムを減らす(足りなければ何もせず false)
	virtual bool RemoveItem(ItemID id, uint32_t count) { return inventory_.RemoveItem(id, count); }
	// 手に持っているアイテムを取得
	virtual const ItemID GetHaveItem() const { return inventory_.GetCurrentSelectedItemID(); }
	// 手に持っているアイテムの採掘力を取得
	virtual float GetHaveItemMiningPower() const { return inventory_.GetCurrentSelectedItemMiningPower(); }
	// 手に持っているアイテムのアニメーションを再生
	virtual void PlayItemMotion(ItemMotion motion);
	virtual ItemMotion GetCurrentItemMotion() const;
	virtual bool IsItemMotionFinished() const;
	// 手に持っているアイテムのスケールを拡大
	virtual void ScaleUpItem() { haveItem_.ScaleUp(); }
	virtual void SpeedUpItem() { haveItem_.SpeedUp(); }
	// スキルの効果を手に持っているアイテムに反映(振る速さの増加率・大きさの増加量)
	virtual void SetHaveItemSkillBonus(float speedRate, float extraScale) { haveItem_.SetSkillBonus(speedRate, extraScale); }



	// 手に持っているアイテムのコライダーを取得
	virtual const ColliderShape& GetHaveItemWorldCollider() const { return haveItem_.GetWorldCollider(); }

	virtual Vector3 GetSpawnPosition(int32_t x, int32_t z) const;

protected:
	EventBus* eventBus_ = nullptr;

	RenderObject render_;		// 描画データ

	int32_t characterID_ = -1;		// キャラクターID

	Matrix4x4 worldMatrix_;		// 自身のワールド行列

	float jumpPower_ = 6.0f;	// ジャンプ力
	float speed_ = 6.0f;		// 移動速度
	float hp_ = 20.0f;			// 体力
	float maxHP_ = 20.0f;		// 最大体力
	float defense_ = 0.0f;		// 防御力

	int32_t stepUpBlockCount_ = 1;		// 接地中に自動で登れる段差の高さ(ブロック数。0で登らない)
	int32_t stepDownBlockCount_ = 1;	// 接地中に床へ吸着して降りられる段差の高さ(ブロック数。0で吸着しない)
	float fallDamageSpeed_ = 12.0f;		// 着地したときの落下速度(distance/sec)がこれを超えたらダメージ


	VectorDynamics translate_;
	VectorDynamics scale_;
	VectorDynamics rotate_;

	float viewPhi_ = 0.0f;
	float viewTheta_ = 0.0f;
};

