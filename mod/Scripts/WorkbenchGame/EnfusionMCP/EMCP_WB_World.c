/**
 * EMCP_WB_World.c - World building helpers that work in a sub-scene world (edit mode).
 *
 * All the input goes in the "data" string, one record per line, fields separated by "|".
 *
 * Actions:
 *   camera   "x y z|dx dy dz"                    move the editor camera (position, look direction)
 *   query    "x z radius [filter]"               entities of the loaded world within the radius
 *   create   lines "prefab|name|x|z|yaw|dy"      entities resting on the terrain (+dy) in layer "layer"
 *   move     lines "name|x|z|yaw|dy"             move existing entities (by name or @prefabText)
 *   delete   "prefix"                            delete the entities whose name starts with prefix
 *   find     "text"                              editable entities whose name or prefab contains text
 *
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_World"
 */

class EMCP_WB_WorldRequest : JsonApiStruct
{
	string action;
	string data;
	string layer;

	void EMCP_WB_WorldRequest()
	{
		RegV("action");
		RegV("data");
		RegV("layer");
	}
}

class EMCP_WB_WorldResponse : JsonApiStruct
{
	string status;
	string message;
	string data;
	int count;

	void EMCP_WB_WorldResponse()
	{
		RegV("status");
		RegV("message");
		RegV("data");
		RegV("count");
	}
}

class EMCP_WB_World : NetApiHandler
{
	protected static const int MAX_ROWS = 400;

	protected ref array<IEntity> m_aFound = {};

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_WorldRequest();
	}

	//------------------------------------------------------------------------------------------------
	protected bool AddFound(IEntity entity)
	{
		m_aFound.Insert(entity);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected static float Round1(float value)
	{
		return Math.Round(value * 10) / 10;
	}

	//------------------------------------------------------------------------------------------------
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_WorldRequest req = EMCP_WB_WorldRequest.Cast(request);
		EMCP_WB_WorldResponse resp = new EMCP_WB_WorldResponse();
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

		array<string> lines = {};
		array<string> p = {};

		if (req.action == "camera")
		{
			req.data.Split("|", p, false);
			if (p.Count() < 2)
			{
				resp.message = "camera needs 'x y z|dx dy dz'";
				return resp;
			}

			vector pos = EMCP_WB_Util.ParseVec(p[0]);
			vector dir = EMCP_WB_Util.ParseVec(p[1]);
			if (dir.Length() < 0.001)
				dir = "0 -1 0.01";

			api.SetCamera(pos, dir.Normalized());
			resp.status = "ok";
			resp.message = "Camera at " + EMCP_WB_Util.V(pos);
			return resp;
		}

		if (req.action == "query")
		{
			req.data.Split(" ", p, true);
			if (p.Count() < 3)
			{
				resp.message = "query needs 'x z radius [filter]'";
				return resp;
			}

			float qx = p[0].ToFloat();
			float qz = p[1].ToFloat();
			float radius = p[2].ToFloat();
			string filter;
			if (p.Count() > 3)
				filter = p[3];

			filter.ToLower();
			vector center = Vector(qx, EMCP_WB_Util.SurfaceY(api, qx, qz), qz);
			m_aFound.Clear();
			api.GetWorld().QueryEntitiesBySphere(center, radius, AddFound, null, EQueryEntitiesFlags.ALL);

			int listed;
			foreach (IEntity entity : m_aFound)
			{
				if (!entity || entity.GetParent())
					continue;

				string prefab;
				EntityPrefabData prefabData = entity.GetPrefabData();
				if (prefabData)
					prefab = prefabData.GetPrefabName();

				if (prefab.IsEmpty())
					prefab = entity.ClassName();

				prefab = EMCP_WB_Util.ShortPrefab(prefab);
				string entityName = entity.GetName();
				if (!filter.IsEmpty())
				{
					string lower = prefab + " " + entityName;
					lower.ToLower();
					if (!lower.Contains(filter))
						continue;
				}

				// prefab|name|x|y|z|yaw|local bounds: minX maxX minZ maxZ height
				vector o = entity.GetOrigin();
				vector mins, maxs;
				entity.GetBounds(mins, maxs);
				vector angles = entity.GetYawPitchRoll();
				string row = prefab + "|" + entityName + "|" + Round1(o[0]).ToString() + "|" + Round1(o[1]).ToString();
				row += "|" + Round1(o[2]).ToString() + "|" + Math.Round(angles[0]).ToString() + "|";
				row += Round1(mins[0]).ToString() + " " + Round1(maxs[0]).ToString() + " ";
				row += Round1(mins[2]).ToString() + " " + Round1(maxs[2]).ToString() + " " + Round1(maxs[1]).ToString();
				resp.data += row + "\n";
				listed++;
				if (listed >= MAX_ROWS)
					break;
			}

			m_aFound.Clear();
			resp.count = listed;
			resp.message = "Found " + listed + " entities";
			resp.status = "ok";
			return resp;
		}

		if (req.action == "find")
		{
			string text = req.data;
			text.ToLower();
			int total = api.GetEditorEntityCount();
			int subScene = api.GetCurrentSubScene();
			int matched;
			for (int i = 0; i < total; i++)
			{
				IEntitySource src = api.GetEditorEntity(i);
				if (!src || src.GetSubScene() != subScene)
					continue;

				string prefabPath;
				BaseContainer ancestor = src.GetAncestor();
				if (ancestor)
					prefabPath = ancestor.GetResourceName();

				string haystack = src.GetName() + " " + prefabPath;
				haystack.ToLower();
				if (!text.IsEmpty() && !haystack.Contains(text))
					continue;

				matched++;
				if (matched > MAX_ROWS)
					continue;

				// name|class|prefab|layer|x y z
				string whereAt;
				IEntity live = api.SourceToEntity(src);
				if (live)
					whereAt = EMCP_WB_Util.V(live.GetOrigin());

				string found = src.GetName() + "|" + src.GetClassName() + "|" + EMCP_WB_Util.ShortPrefab(prefabPath);
				found += "|" + api.GetEntitySubsceneLayer(subScene, src) + "|" + whereAt;
				resp.data += found + "\n";
			}

			resp.count = matched;
			resp.message = "Matched " + matched + " editable entities in sub-scene " + subScene;
			resp.status = "ok";
			return resp;
		}

		if (req.action == "create")
		{
			string layerInfo;
			int layer = EMCP_WB_Util.ResolveLayer(api, req.layer, true, layerInfo);
			if (layer < 0)
			{
				resp.message = layerInfo;
				return resp;
			}

			req.data.Split("\n", lines, true);
			int created, failed;
			api.BeginEntityAction("MCP: batch create");
			foreach (string createRow : lines)
			{
				p.Clear();
				createRow.Split("|", p, false);
				if (p.Count() < 6)
					continue;

				float x = p[2].ToFloat();
				float z = p[3].ToFloat();
				float dy = p[5].ToFloat();
				vector at = Vector(x, EMCP_WB_Util.SurfaceY(api, x, z) + dy, z);
				vector createAngles = Vector(0, p[4].ToFloat(), 0);
				IEntitySource createdSrc = api.CreateEntity(p[0], p[1], layer, null, at, createAngles);
				if (createdSrc)
				{
					created++;
					EMCP_WB_Util.FixHeight(api, createdSrc, at, dy);
				}
				else
				{
					failed++;
					resp.data += "FAILED " + p[1] + " " + p[0] + "\n";
				}
			}

			api.EndEntityAction();
			resp.count = created;
			resp.message = "Created " + created + ", failed " + failed + " | " + layerInfo;
			if (failed == 0 || created > 0)
				resp.status = "ok";

			return resp;
		}

		if (req.action == "move")
		{
			req.data.Split("\n", lines, true);
			int moved;
			api.BeginEntityAction("MCP: batch move");
			foreach (string moveRow : lines)
			{
				p.Clear();
				moveRow.Split("|", p, false);
				if (p.Count() < 5)
					continue;

				IEntitySource movedSrc = EMCP_WB_Util.FindByName(api, p[0]);
				if (!movedSrc)
				{
					resp.data += "NOT FOUND " + p[0] + "\n";
					continue;
				}

				float mx = p[1].ToFloat();
				float mz = p[2].ToFloat();
				float mdy = p[4].ToFloat();
				vector to = Vector(mx, EMCP_WB_Util.SurfaceY(api, mx, mz) + mdy, mz);
				api.SetVariableValue(movedSrc, null, "coords", EMCP_WB_Util.V(to));
				api.SetVariableValue(movedSrc, null, "angles", "0 " + p[3] + " 0");
				EMCP_WB_Util.FixHeight(api, movedSrc, to, mdy);
				moved++;
			}

			api.EndEntityAction();
			resp.count = moved;
			resp.message = "Moved " + moved;
			resp.status = "ok";
			return resp;
		}

		if (req.action == "delete")
		{
			if (req.data.Length() < 3)
			{
				resp.message = "delete needs a name prefix of at least 3 characters";
				return resp;
			}

			array<IEntitySource> victims = {};
			int entityCount = api.GetEditorEntityCount();
			for (int d = 0; d < entityCount; d++)
			{
				IEntitySource victim = api.GetEditorEntity(d);
				if (victim && victim.GetName().StartsWith(req.data))
					victims.Insert(victim);
			}

			api.BeginEntityAction("MCP: batch delete");
			api.DeleteEntities(victims);
			api.EndEntityAction();
			resp.count = victims.Count();
			resp.message = "Deleted " + victims.Count();
			resp.status = "ok";
			return resp;
		}

		resp.message = "Unknown action: " + req.action + ". Valid: camera, query, find, create, move, delete";
		return resp;
	}
}
