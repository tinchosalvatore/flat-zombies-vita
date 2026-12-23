import sys,re,collections,UnityPy,lz4.block
env=UnityPy.load(sys.argv[1]); w=re.compile(rb'#version 300 es.*?(?=\x00)',re.S)
fl=lambda v:[y for x in v for y in (x if isinstance(x,list) else [x])]
for o in env.objects:
    if o.type.name!='Shader': continue
    d=o.read(); n=d.m_ParsedForm.m_Name
    if not (n.startswith(('Custom','Sprites','UI/','Skybox')) or 'Distance Field' in n): continue
    blob=bytes(d.compressedBlob); out=b''
    for p,a,c,u in zip(d.platforms,d.offsets,d.compressedLengths,d.decompressedLengths):
        if int(p)!=9: continue
        for x,y,z in zip(fl([a]),fl([c]),fl([u])):
            try: out+=lz4.block.decompress(blob[x:x+y],uncompressed_size=z)
            except Exception as e: print('err',e)
    k=collections.Counter(re.findall(rb'\b(texelFetch|textureLod|textureSize|dFdx|uint|uvec\d|sampler2DArray|gl_FragDepth|discard|FRAMEBUFFER_FETCH|inout|std140|gl_InstanceID)\b',out))
    print(n,'programas',out.count(b'#version 300 es'),'| ES31+',len(re.findall(rb'#version 3[12]0',out)),dict((a.decode(),b) for a,b in k.items()))
