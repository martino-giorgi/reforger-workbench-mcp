/**
 * EMCP_WB_Layers.c - Layer management handler
 *
 * Actions: list, getActive, setActive, create, getEntityLayer, moveEntity,
 *          isVisible, getInfo, lock, unlock, toggleLock
 * A layer is given as its path/name ("default", "Campo") or its numeric id.
 * All actions work on the current sub-scene unless subScene is given.
 *
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_Layers"
 */

class EMCP_WB_LayersRequest : JsonApiStruct
{
	string action;
	int subScene;
	string entityName;
	string layerPath;
	string name;
	string parentPath;

	void EMCP_WB_LayersRequest()
	{
		RegV("action");
		RegV("subScene");
		RegV("entityName");
		RegV("layerPath");
		RegV("name");
		RegV("parentPath");
		subScene = -1;
	}
}

class EMCP_WB_LayersResponse : JsonApiStruct
{
	string status;
	string message;
	string action;
	int currentSubScene;
	int layerID;
	string layerPath;
	string activeLayer;
	bool layerVisible;
	bool layerLocked;
	bool layerActive;
	int layerEntityCount;

	// Layer data collected for list
	ref array<int> m_aLayerIDs = {};
	ref array<string> m_aPaths = {};
	ref array<int> m_aEntityCounts = {};
	ref array<bool> m_aVisible = {};
	ref array<bool> m_aLocked = {};
	ref array<bool> m_aActive = {};

	void EMCP_WB_LayersResponse()
	{
		RegV("status");
		RegV("message");
		RegV("action");
		RegV("currentSubScene");
		RegV("layerID");
		RegV("layerPath");
		RegV("activeLayer");
		RegV("layerVisible");
		RegV("layerLocked");
		RegV("layerActive");
		RegV("layerEntityCount");
	}

	override void OnPack()
	{
		if (m_aLayerIDs.Count() == 0)
			return;

		StartArray("layers");
		for (int i = 0; i < m_aLayerIDs.Count(); i++)
		{
			StartObject("");
			StoreInteger("layerID", m_aLayerIDs[i]);
			StoreString("path", m_aPaths[i]);
			StoreInteger("entityCount", m_aEntityCounts[i]);
			StoreBoolean("visible", m_aVisible[i]);
			StoreBoolean("locked", m_aLocked[i]);
			StoreBoolean("active", m_aActive[i]);
			EndObject();
		}
		EndArray();
	}
}

class EMCP_WB_Layers : NetApiHandler
{
	//! Highest layer id probed by "list" and how many empty ids in a row end the scan
	protected static const int MAX_LAYER_ID = 256;
	protected static const int MAX_GAP = 16;

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_LayersRequest();
	}

	//------------------------------------------------------------------------------------------------
	//! Entities of that sub-scene per layer id
	protected static void CountEntities(WorldEditorAPI api, int subScene, notnull map<int, int> counts)
	{
		int entityCount = api.GetEditorEntityCount();
		for (int i = 0; i < entityCount; i++)
		{
			IEntitySource entSrc = api.GetEditorEntity(i);
			if (!entSrc || entSrc.GetSubScene() != subScene)
				continue;

			int lid = entSrc.GetLayerID();
			counts.Set(lid, counts.Get(lid) + 1);
		}
	}

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_LayersRequest req = EMCP_WB_LayersRequest.Cast(request);
		EMCP_WB_LayersResponse resp = new EMCP_WB_LayersResponse();
		resp.action = req.action;
		resp.status = "error";

		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor)
		{
			resp.message = "WorldEditor module not available";
			return resp;
		}

		WorldEditorAPI api = worldEditor.GetApi();
		if (!api)
		{
			resp.message = "WorldEditorAPI not available (play mode?)";
			return resp;
		}

		int subScene = api.GetCurrentSubScene();
		resp.currentSubScene = subScene;
		if (req.subScene >= 0 && req.subScene != subScene && req.action != "list")
		{
			resp.message = "Only the current sub-scene (" + subScene + ") can be changed; sub-scene " + req.subScene + " is read-only from here";
			return resp;
		}

		int activeId = api.GetCurrentEntityLayerId();
		resp.activeLayer = api.GetSubsceneLayerPath(subScene, activeId);

		if (req.action == "list")
		{
			int listScene = subScene;
			if (req.subScene >= 0)
				listScene = req.subScene;

			map<int, int> counts = new map<int, int>();
			CountEntities(api, listScene, counts);

			int gap;
			for (int id = 0; id < MAX_LAYER_ID && gap < MAX_GAP; id++)
			{
				string path = api.GetSubsceneLayerPath(listScene, id);
				if (path.IsEmpty())
				{
					gap++;
					continue;
				}

				gap = 0;
				resp.m_aLayerIDs.Insert(id);
				resp.m_aPaths.Insert(path);
				resp.m_aEntityCounts.Insert(counts.Get(id));
				resp.m_aVisible.Insert(api.IsEntityLayerVisible(listScene, id));
				resp.m_aLocked.Insert(api.IsEntityLayerLocked(listScene, id));
				resp.m_aActive.Insert(listScene == subScene && id == activeId);
			}

			resp.status = "ok";
			resp.message = "Found " + resp.m_aLayerIDs.Count() + " layers in sub-scene " + listScene;
			return resp;
		}

		if (req.action == "getActive")
		{
			resp.layerID = activeId;
			resp.layerPath = resp.activeLayer;
			resp.status = "ok";
			resp.message = "Active layer: '" + resp.activeLayer + "' (id " + activeId + ", sub-scene " + subScene + ")";
			return resp;
		}

		if (req.action == "create")
		{
			if (req.name.IsEmpty())
			{
				resp.message = "name parameter required for create";
				return resp;
			}

			string createdPath = api.CreateSubsceneLayer(subScene, req.name, req.parentPath);
			int createdId = api.GetSubsceneLayerId(subScene, createdPath);
			string check = api.GetSubsceneLayerPath(subScene, createdId);
			if (createdPath.IsEmpty() || check.IsEmpty() || !check.EndsWith(req.name))
			{
				resp.message = "Layer '" + req.name + "' was not created (returned path '" + createdPath + "')";
				return resp;
			}

			resp.layerID = createdId;
			resp.layerPath = check;
			resp.status = "ok";
			resp.message = "Created layer '" + check + "' (id " + createdId + ")";
			return resp;
		}

		if (req.action == "getEntityLayer" || req.action == "moveEntity")
		{
			IEntitySource entSrc = EMCP_WB_Util.FindByName(api, req.entityName);
			if (!entSrc)
			{
				resp.message = "Entity not found: " + req.entityName;
				return resp;
			}

			if (req.action == "moveEntity")
			{
				string moveInfo;
				int moveTo = EMCP_WB_Util.ResolveLayer(api, req.layerPath, false, moveInfo);
				if (req.layerPath.IsEmpty() || moveTo < 0)
				{
					resp.message = "moveEntity needs an existing layerPath: " + moveInfo;
					return resp;
				}

				api.BeginEntityAction("MCP: move entity to layer");
				bool movedOk = api.SetEntitySubsceneLayer(subScene, entSrc, api.GetSubsceneLayerPath(subScene, moveTo));
				api.EndEntityAction();
				if (!movedOk)
				{
					resp.message = "SetEntitySubsceneLayer returned false for '" + req.entityName + "'";
					return resp;
				}
			}

			resp.layerID = entSrc.GetLayerID();
			resp.layerPath = api.GetEntitySubsceneLayer(subScene, entSrc);
			resp.status = "ok";
			resp.message = "Entity '" + req.entityName + "' is on layer '" + resp.layerPath + "' (id " + resp.layerID + ")";
			return resp;
		}

		// Everything below works on one existing layer
		string info;
		int layerId = EMCP_WB_Util.ResolveLayer(api, req.layerPath, false, info);
		if (req.layerPath.IsEmpty() || layerId < 0)
		{
			resp.message = "layerPath (layer name, path or id) required for " + req.action + ": " + info;
			return resp;
		}

		string layerPath = api.GetSubsceneLayerPath(subScene, layerId);
		if (layerPath.IsEmpty())
		{
			resp.message = "No layer with id " + layerId + " in sub-scene " + subScene;
			return resp;
		}

		resp.layerID = layerId;
		resp.layerPath = layerPath;

		if (req.action == "setActive")
		{
			api.SetActiveSubsceneLayer(subScene, layerPath);
			int nowActive = api.GetCurrentEntityLayerId();
			resp.activeLayer = api.GetSubsceneLayerPath(subScene, nowActive);
			if (nowActive != layerId)
			{
				resp.message = "SetActiveSubsceneLayer did not switch: active is still '" + resp.activeLayer + "'";
				return resp;
			}

			resp.message = "Active layer is now '" + layerPath + "'";
		}
		else if (req.action == "lock")
		{
			api.LockEntityLayer(subScene, layerId);
			resp.message = "Layer '" + layerPath + "' locked";
		}
		else if (req.action == "unlock")
		{
			api.UnlockEntityLayer(subScene, layerId);
			resp.message = "Layer '" + layerPath + "' unlocked";
		}
		else if (req.action == "toggleLock")
		{
			if (api.IsEntityLayerLocked(subScene, layerId))
				api.UnlockEntityLayer(subScene, layerId);
			else
				api.LockEntityLayer(subScene, layerId);

			resp.message = "Layer '" + layerPath + "' lock toggled";
		}
		else if (req.action == "isVisible" || req.action == "getInfo")
		{
			map<int, int> infoCounts = new map<int, int>();
			CountEntities(api, subScene, infoCounts);
			resp.layerEntityCount = infoCounts.Get(layerId);
			resp.message = "Layer '" + layerPath + "': " + resp.layerEntityCount + " entities";
		}
		else
		{
			resp.message = "Unknown or unsupported action: " + req.action + ". Valid: list, getActive, setActive, create, getEntityLayer, moveEntity, isVisible, getInfo, lock, unlock, toggleLock. (delete, rename and setVisibility are not exposed by the Workbench script API.)";
			return resp;
		}

		resp.layerVisible = api.IsEntityLayerVisible(subScene, layerId);
		resp.layerLocked = api.IsEntityLayerLocked(subScene, layerId);
		resp.layerActive = api.GetCurrentEntityLayerId() == layerId;
		resp.status = "ok";
		return resp;
	}
}
