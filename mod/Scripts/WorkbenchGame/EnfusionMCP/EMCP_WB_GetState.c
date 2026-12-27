/**
 * EMCP_WB_GetState.c - Full state snapshot handler
 *
 * Returns a comprehensive snapshot of the current Workbench/WorldEditor state.
 * No request parameters needed.
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_GetState"
 */

class EMCP_WB_GetStateRequest : JsonApiStruct
{
	void EMCP_WB_GetStateRequest()
	{
		// No request parameters
	}
}

class EMCP_WB_GetStateResponse : JsonApiStruct
{
	string status;
	string message;
	string mode;
	string detail;
	string worldPath;
	int entityCount;
	int selectedCount;
	int currentSubScene;
	int subSceneCount;
	int activeLayerId;
	string activeLayer;
	bool isPrefabEditMode;
	string boundsMin;
	string boundsMax;
	string cameraPos;
	string cameraDir;
	string playerPos;

	// Selected entity names
	ref array<string> m_aSelectedNames;

	void EMCP_WB_GetStateResponse()
	{
		RegV("status");
		RegV("message");
		RegV("mode");
		RegV("detail");
		RegV("worldPath");
		RegV("entityCount");
		RegV("selectedCount");
		RegV("currentSubScene");
		RegV("subSceneCount");
		RegV("activeLayerId");
		RegV("activeLayer");
		RegV("isPrefabEditMode");
		RegV("boundsMin");
		RegV("boundsMax");
		RegV("cameraPos");
		RegV("cameraDir");
		RegV("playerPos");

		m_aSelectedNames = {};
	}

	override void OnPack()
	{
		StartArray("selectedNames");
		for (int i = 0; i < m_aSelectedNames.Count(); i++)
		{
			StoreString("", m_aSelectedNames[i]);
		}
		EndArray();
	}
}

class EMCP_WB_GetState : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_GetStateRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_GetStateResponse resp = new EMCP_WB_GetStateResponse();
		resp.status = "ok";
		resp.mode = EMCP_WB_Util.DetectMode(resp.detail);

		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor)
		{
			resp.message = "WorldEditor module not loaded";
			return resp;
		}

		vector bMin, bMax;
		if (worldEditor.GetTerrainBounds(bMin, bMax))
		{
			resp.boundsMin = EMCP_WB_Util.V(bMin);
			resp.boundsMax = EMCP_WB_Util.V(bMax);
		}

		// Player position, when the game is running
		ArmaReforgerScripted game = GetGame();
		if (resp.mode == "play" && game && game.GetPlayerController())
		{
			IEntity controlled = game.GetPlayerController().GetControlledEntity();
			if (controlled)
				resp.playerPos = EMCP_WB_Util.V(controlled.GetOrigin());
		}

		WorldEditorAPI api = worldEditor.GetApi();
		if (!api)
		{
			resp.message = "Play mode (WorldEditorAPI not available)";
			return resp;
		}

		api.GetWorldPath(resp.worldPath);
		resp.entityCount = api.GetEditorEntityCount();
		resp.selectedCount = api.GetSelectedEntitiesCount();
		resp.currentSubScene = api.GetCurrentSubScene();
		resp.subSceneCount = api.GetNumSubScenes();
		resp.isPrefabEditMode = worldEditor.IsPrefabEditMode();

		if (!resp.worldPath.IsEmpty())
		{
			resp.activeLayerId = api.GetCurrentEntityLayerId();
			resp.activeLayer = api.GetSubsceneLayerPath(resp.currentSubScene, resp.activeLayerId);

			BaseWorld world = api.GetWorld();
			if (world)
			{
				vector cam[4];
				world.GetCurrentCamera(cam);
				resp.cameraPos = EMCP_WB_Util.V(cam[3]);
				resp.cameraDir = EMCP_WB_Util.V(cam[2]);
			}
		}

		// Selected entity names (cap at 50)
		int maxSel = resp.selectedCount;
		if (maxSel > 50)
			maxSel = 50;

		for (int i = 0; i < maxSel; i++)
		{
			IEntitySource selSrc = api.GetSelectedEntity(i);
			if (selSrc)
				resp.m_aSelectedNames.Insert(selSrc.GetName());
			else
				resp.m_aSelectedNames.Insert("");
		}

		if (resp.worldPath.IsEmpty())
			resp.message = "No world loaded";
		else
			resp.message = "State snapshot: " + resp.entityCount.ToString() + " entities, " + resp.selectedCount.ToString() + " selected";

		return resp;
	}
}
