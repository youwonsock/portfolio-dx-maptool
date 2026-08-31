#pragma once
class SkyBox : public MonoBehaviour
{
private:
	std::shared_ptr<Shader> shader;
	std::shared_ptr<Texture> texture;

	std::shared_ptr<Mesh> skyMesh;

public:
	bool Init() override;
	void Render() override;
	void Release() override;

	SkyBox();	
	~SkyBox();
};

