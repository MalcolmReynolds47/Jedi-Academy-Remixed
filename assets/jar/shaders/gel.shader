gfx/jar/gel_coating
{
    polygonOffset
    sort decal
    cull none
    {
        clampmap gfx/jar/gel.png
        blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
        rgbGen exactVertex
        alphaGen vertex
    }
}

gfx/jar/gel_drop
{
    cull none
    {
        clampmap gfx/jar/gel.png
        blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
        rgbGen exactVertex
        alphaGen vertex
    }
}
