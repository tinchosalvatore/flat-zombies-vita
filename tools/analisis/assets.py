import sys,collections,re,UnityPy
for path in sys.argv[1:]:
    env=UnityPy.load(path); T=collections.Counter(); C=collections.Counter(); fm=collections.defaultdict(lambda:[0,0]); big=[]; au=[0,0,collections.Counter()]; perfile=collections.Counter(); sh=[]; ver=set()
    for o in env.objects:
        n=o.type.name; C[n]+=1; f=o.assets_file.name; ver.add((o.assets_file.unity_version,str(o.assets_file.target_platform)))
        try:
            if n=='Texture2D':
                d=o.read(); s=d.m_CompleteImageSize*max(1,d.m_ImageCount); k=str(d.m_TextureFormat).split('.')[-1]
                fm[k][0]+=1; fm[k][1]+=s; perfile[f]+=s; big.append((s,d.m_Width,d.m_Height,k,d.m_MipCount,d.m_Name,f))
            elif n=='AudioClip':
                d=o.read(); au[0]+=1; au[1]+=d.m_Resource.m_Size if d.m_Resource else 0; au[2][(d.m_CompressionFormat,d.m_LoadType)]+=1
            elif n=='Shader':
                d=o.read(); sh.append((d.m_ParsedForm.m_Name if d.m_ParsedForm else d.m_Name, list(d.platforms or [])))
        except Exception as e: C['ERR '+n+' '+type(e).__name__]+=1
    print('#####',path.split('/')[-1][:60],ver); print(dict(C.most_common(22)))
    print('TEX',{k:(v[0],round(v[1]/1e6,1)) for k,v in fm.items()},'total MB',round(sum(v[1] for v in fm.values())/1e6,1))
    print('por archivo',[(k,round(v/1e6,1)) for k,v in perfile.most_common(12)])
    for b in sorted(big,reverse=True)[:12]: print('  ',round(b[0]/1e6,2),*b[1:])
    print('AUDIO',au[0],round(au[1]/1e6,1),'MB',dict(au[2])); print('SHADERS',len(sh),collections.Counter(str(p) for _,p in sh)); print('  ',[s for s,_ in sh][:70])
