/**
 * EMCP_WB_Terrain.c - Terrain operations handler
 *
 * Actions: getHeight (x, z or a batch in "points" = "x z;x z;..."), getBounds
 * Called via NET API TCP protocol: APIFunc = "EMCP_WB_Terrain"
 */

class EMCP_WB_TerrainRequest : JsonApiStruct
{
	string action;
	string x;
	string z;
	string points;

	void EMCP_WB_TerrainRequest()
	{
		RegV("action");
		RegV("x");
		RegV("z");
		RegV("points");
	}
}

class EMCP_WB_TerrainResponse : JsonApiStruct
{
	string status;
	string message;
	string action;
	float height;
	string heights;
	string boundsMin;
	string boundsMax;

	void EMCP_WB_TerrainResponse()
	{
		RegV("status");
		RegV("message");
		RegV("action");
		RegV("height");
		RegV("heights");
		RegV("boundsMin");
		RegV("boundsMax");
	}
}

class EMCP_WB_Terrain : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EMCP_WB_TerrainRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EMCP_WB_TerrainRequest req = EMCP_WB_TerrainRequest.Cast(request);
		EMCP_WB_TerrainResponse resp = new EMCP_WB_TerrainResponse();
		resp.action = req.action;

		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor)
		{
			resp.status = "error";
			resp.message = "WorldEditor module not available";
			return resp;
		}

		if (req.action == "getHeight")
		{
			WorldEditorAPI api = worldEditor.GetApi();
			if (!api)
			{
				resp.status = "error";
				resp.message = "WorldEditorAPI not available (play mode?)";
				return resp;
			}

			string points = req.points;
			if (points.IsEmpty())
				points = req.x + " " + req.z;

			array<string> list = {};
			array<string> p = {};
			points.Split(";", list, true);
			int sampled;
			foreach (string point : list)
			{
				p.Clear();
				point.Split(" ", p, true);
				if (p.Count() < 2)
					continue;

				float y = EMCP_WB_Util.SurfaceY(api, p[0].ToFloat(), p[1].ToFloat());
				if (sampled == 0)
					resp.height = y;
				else
					resp.heights += ";";

				resp.heights += y.ToString();
				sampled++;
			}

			if (sampled == 0)
			{
				resp.status = "error";
				resp.message = "No valid point: give x and z, or points = 'x z;x z'";
				return resp;
			}

			resp.status = "ok";
			resp.message = "Sampled " + sampled + " point(s)";
		}
		else if (req.action == "getBounds")
		{
			vector boundsMinVec, boundsMaxVec;
			bool result = worldEditor.GetTerrainBounds(boundsMinVec, boundsMaxVec);

			if (result)
			{
				resp.boundsMin = EMCP_WB_Util.V(boundsMinVec);
				resp.boundsMax = EMCP_WB_Util.V(boundsMaxVec);
				resp.status = "ok";
				resp.message = "Terrain bounds retrieved";
			}
			else
			{
				resp.status = "error";
				resp.message = "GetTerrainBounds returned false (no terrain loaded?)";
			}
		}
		else
		{
			resp.status = "error";
			resp.message = "Unknown action: " + req.action + ". Valid: getHeight, getBounds";
		}

		return resp;
	}
}
