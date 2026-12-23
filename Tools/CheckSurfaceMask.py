"""UE editor check for the released surface mask. Run on an installed copy."""
import unreal as u
L=u.MaterialEditingLibrary
lib=u.EditorAssetLibrary
fn=lib.load_asset('/VertexColorPaint/MF_SurfaceMask')
base=lib.load_asset('/VertexColorPaint/M_ThreeLayers')
preview=lib.load_asset('/VertexColorPaint/M_BrushPreview')
def nodes(obj):
    return [a for a in u.ObjectIterator(u.MaterialExpression) if u.SystemLibrary.is_valid(a) and a.get_outer()==obj]
def inputs(node):
    return list(L.get_inputs_for_material_expression(base,node))
def inspect_mask():
    expressions=nodes(fn)
    pins=['RGBA','RGB','R','G','B','A']
    outs=sorted([x for x in expressions if isinstance(x,u.MaterialExpressionFunctionOutput)],key=lambda x:x.get_editor_property('sort_priority'))
    actual=[str(x.get_editor_property('output_name')) for x in outs]
    assert actual==pins,actual
    custom=inputs(outs[0])[0]
    assert isinstance(custom,u.MaterialExpressionCustom)
    sources=inputs(custom)
    assert len(sources)==4 and all(sources)
    assert [str(x.get_editor_property('parameter_name')) for x in sources[1:]]==['VCP_SurfaceDabs_v2','VCP_SurfaceCount_v2','VCP_GridOrigin_v3']
    assert isinstance(sources[0],u.MaterialExpressionLocalPosition)
    keep=[custom,*sources,*outs]
    for pin,out in zip(pins[1:],outs[1:]):
        m=inputs(out)[0]
        assert isinstance(m,u.MaterialExpressionComponentMask) and inputs(m)==[custom],pin
        assert ''.join(c for c in 'RGBA' if m.get_editor_property(c.lower()))==pin
        keep.append(m)
    assert len(expressions)==16 and set(keep)==set(expressions),[x.get_name() for x in expressions if x not in keep]
    positions=[L.get_material_expression_node_position(n) for n in expressions]
    assert len(set(positions))==len(expressions),positions
    for j,(x,y) in enumerate(positions):
        for xx,yy in positions[:j]:
            assert abs(x-xx)>=300 or abs(y-yy)>=200,((x,y),(xx,yy))
    u.log('VCP_AUDIT clean 16 nodes, unique connected outputs '+','.join(actual))
    for mat,expected in [(base,['R','G']),(preview,['RGB'])]:
        expressions=nodes(mat)
        root_type=u.MaterialExpressionBreakMaterialAttributes if mat==base else u.MaterialExpressionCustom
        roots=[x for x in expressions if isinstance(x,root_type)]
        assert len(roots)==1
        linked=set()
        def trace(n):
            if n and n not in linked:
                linked.add(n)
                for parent in inputs(n):trace(parent)
        trace(roots[0])
        assert set(expressions)==linked and len(linked)==(16 if mat==base else 2),[n.get_name() for n in expressions if n not in linked]
        assert len({tuple(L.get_material_expression_node_position(n)) for n in expressions})==len(expressions)
        calls=[x for x in expressions if isinstance(x,u.MaterialExpressionMaterialFunctionCall) and x.get_editor_property('material_function')==fn]
        assert len(calls)==1
        call=calls[0]
        consumers=[x for x in expressions if call in inputs(x)]
        outputs=[str(L.get_input_node_output_name_for_material_expression(n,call)) for n in consumers]
        u.log('VCP_AUDIT '+mat.get_name()+' '+str(outputs))
        assert sorted(outputs)==sorted(expected),outputs
        L.recompile_material(mat)
    u.log('VCP_AUDIT PASS')
inspect_mask()


