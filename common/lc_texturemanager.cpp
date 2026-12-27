#include "lc_global.h"
#include "lc_texturemanager.h"
#include "lc_file.h"
#include "lc_imagereader.h"
#include "lc_string.h"
#include "lc_texture.h"

lcTextureManager::~lcTextureManager()
{
	Clear();
}

bool lcTextureManager::HasReferences() const
{
	QMutexLocker Lock(&mMutex);

	for (const lcTexture* Texture : mTextures)
		if (Texture->GetRefCount())
			return true;

	return false;
}

void lcTextureManager::Clear()
{
	QMutexLocker Lock(&mMutex);

	for (lcTexture* Texture : mTextures)
		delete Texture;

	mTextures.clear();
}

void lcTextureManager::AddTextureReference(lcTexture* Texture)
{
	QMutexLocker Lock(&mMutex);

	Texture->AddRef();
}

lcTexture* lcTextureManager::AcquireTexture(const char* TextureName, const lcFileSource& Source, const QString& ProjectPath)
{
	if (!TextureName[0] || strlen(TextureName) >= LC_TEXTURE_NAME_LEN)
		return nullptr;

	if (!Source.EmbeddedData && Source.FilePath.isEmpty() && Source.ArchiveIndex == -1)
		return nullptr;

	QMutexLocker Lock(&mMutex);

	for (lcTexture* Texture : mTextures)
	{
		if (Texture->mSource != Source)
			continue;

		Texture->AddRef();

		return Texture;
	}

	lcTexture* Texture = new lcTexture(LC_TEXTURE_MIPMAPS);

	lcstrcpy(Texture->mName, TextureName);
	Texture->mSource = Source;
	Texture->SetTemporary(bool(Source.EmbeddedData) || !ProjectPath.isEmpty());
	Texture->AddRef();

	mTextures.push_back(Texture);

	return Texture;
}

lcTextureBuildResult lcTextureManager::BuildTextureData(lcFile& File)
{
	lcTextureBuildResult Result = DecodeTextureData(File);

	if (!Result.DecodedImage.isNull())
	{
		Result.DecodedImage = lcTexture::PrepareImage(std::move(Result.DecodedImage));

		if (Result.DecodedImage.isNull())
			Result.Error = lcTextureLoadError::DecodeFailed;
	}

	return Result;
}

lcTextureBuildResult lcTextureManager::DecodeTextureData(lcFile& File)
{
	lcTextureBuildResult Result;

	lcResult<QImage> Image = lcUnexpected(QString());

	if (lcMemFile* MemoryFile = dynamic_cast<lcMemFile*>(&File))
	{
		const size_t Length = MemoryFile->mBuffer && MemoryFile->mPosition < MemoryFile->mFileSize ? MemoryFile->mFileSize - MemoryFile->mPosition : 0;

		// Too long files aren't read, so it doesn't matter how long they are.
		if (Length)
			Image = lcReadUntrustedImage(QByteArray::fromRawData(reinterpret_cast<const char*>(MemoryFile->mBuffer) + MemoryFile->mPosition, static_cast<int>(qMin<size_t>(Length, lcImageLimits::MaxFileSize + 1))));
	}
	else if (lcDiskFile* DiskFile = dynamic_cast<lcDiskFile*>(&File))
		Image = lcReadUntrustedImage(DiskFile->GetFile());

	if (Image)
		Result.DecodedImage = std::move(Image.value());
	else
	{
		Result.Error = lcTextureLoadError::DecodeFailed;
		Result.ErrorDetails = Image.error();
	}

	return Result;
}

int lcTextureManager::ReleaseTexture(lcTexture* Texture)
{
	QMutexLocker Lock(&mMutex);

	if (Texture->Release())
		return Texture->GetRefCount();

	if (Texture->IsTemporary())
	{
		std::vector<lcTexture*>::iterator TextureIt = std::find(mTextures.begin(), mTextures.end(), Texture);
		if (TextureIt != mTextures.end())
			mTextures.erase(TextureIt);
		delete Texture;
	}

	return 0;
}
