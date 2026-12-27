/**
 * EMCP_WB_CreateEntity.c - Create entity from prefab in WorldEditor
 *
 * Creates a new entity from a prefab resource path at the specified position.
 * Position and rotation are passed as "x y z" strings.
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_CreateEntity"
 *
 * The signature is: IEntitySource CreateEntity(string prefab, string name, int layerID,
 *                                              IEntitySource parent, vector pos, vector angles)
 */

class EMCP_WB_CreateEntityRequest : JsonApiStruct
{
	string prefab;
	string position;
	string rotation;
	string name;
	int layerID;
	//! Layer name/path (created if missing). Wins over layerID. Empty + layerID -1 = active layer.
	string layer;
	//! 1 = position Y is an offset above the terrain instead of an absolute height
	int snapToTerrain;

	void EMCP_WB_CreateEntityRequest()
	{
		RegV("prefab");
		RegV("position");
		RegV("rotation");
		RegV("name");
		RegV("layerID");
		RegV("layer");
		RegV("snapToTerrain");
		layerID = -1;
	}
}

class EMCP_WB_CreateEntityResponse : JsonApiStruct
{
	string status;
	string message;
	string entityName;
	string entityClass;
	string position;
	string layer;

	void EMCP_WB_CreateEntityResponse()
	{
		RegV("status");
		RegV("message");
		RegV("entityName");
		RegV("entityClass");
		RegV("position");
		RegV("layer");
	}
}

class EMCP_WB_CreateEntity : NetApiHandler
{
	//------------------------------------------------------------------------------------------------
	static vector ParseVectorString(string str)
	{
		return EMCP_WB_Util.ParseVec(str);
	}

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_CreateEntityRequest();
	}

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_CreateEntityRequest req = EMCP_WB_CreateEntityRequest.Cast(request);
		EMCP_WB_CreateEntityResponse resp = new EMCP_WB_CreateEntityResponse();

		if (req.prefab == "")
		{
			resp.status = "error";
			resp.message = "prefab parameter required (resource path, e.g. '{GUID}Prefabs/Entity.et')";
			return resp;
		}

		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor)
		{
			resp.status = "error";
			resp.message = "WorldEditor module not available";
			return resp;
		}

		WorldEditorAPI api = worldEditor.GetApi();
		if (!api)
		{
			resp.status = "error";
			resp.message = "WorldEditorAPI not available (in game mode?)";
			return resp;
		}

		vector pos = EMCP_WB_Util.ParseVec(req.position);
		vector rot = EMCP_WB_Util.ParseVec(req.rotation);

		// Layer: by name (created if missing), else explicit id, else the active layer
		string layerRef = req.layer;
		if (layerRef.IsEmpty() && req.layerID >= 0)
			layerRef = req.layerID.ToString();

		int targetLayer = EMCP_WB_Util.ResolveLayer(api, layerRef, true, resp.layer);
		if (targetLayer < 0)
		{
			resp.status = "error";
			resp.message = resp.layer;
			return resp;
		}

		float offsetY = pos[1];
		if (req.snapToTerrain == 1)
			pos[1] = EMCP_WB_Util.SurfaceY(api, pos[0], pos[2]) + offsetY;

		// Entity name defaults to empty (auto-generated)
		string entityName = req.name;

		api.BeginEntityAction("MCP: Create entity from prefab");

		// CreateEntity(prefab, name, layerID, parent, position, angles)
		IEntitySource entSrc = api.CreateEntity(req.prefab, entityName, targetLayer, null, pos, rot);

		if (!entSrc)
		{
			api.EndEntityAction();
			resp.status = "error";
			resp.message = "CreateEntity returned null. Check prefab path: " + req.prefab;
			return resp;
		}

		// If a name was requested but not set during creation, rename
		if (entityName != "" && entSrc.GetName() != entityName)
		{
			api.RenameEntity(entSrc, entityName);
		}

		if (req.snapToTerrain == 1)
			EMCP_WB_Util.FixHeight(api, entSrc, pos, offsetY);

		api.EndEntityAction();

		resp.entityName = entSrc.GetName();
		resp.entityClass = entSrc.GetClassName();
		resp.position = EMCP_WB_Util.V(pos);
		resp.status = "ok";
		resp.message = "Entity created from prefab: " + req.prefab;

		return resp;
	}
}
