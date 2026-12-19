/*
 * OpenHydroQual - Environmental Modeling Platform
 * Copyright (C) 2025 EnviroInformatics, LLC
 * 
 * This file is part of OpenHydroQual.
 * 
 * OpenHydroQual is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 * 
 * If you use this file in a commercial product, you must purchase a
 * commercial license. Contact arash.massoudieh@enviroinformatics.co for details.
 */


#include "Expression.h"
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <iostream>
#include <Block.h>
#include "System.h"


#define SMALLNUMBER 1e-23
using namespace std;

bool Expression::func_operators_initialized =false;
vector<string> Expression::funcs = vector<string>();
vector<string> Expression::opts = vector<string>();

// True when S[i] ('+' or '-') is the sign of an exponent: the text from token_start to i-1 is a
// numeric mantissa followed by 'e' or 'E' (e.g. "1e", "2.5E", ".5e").
static bool is_exponent_sign(const string &S, unsigned int i, int token_start)
{
    if (i < 2 || token_start < 0 || int(i) - 1 <= token_start) return false;
    if (S[i - 1] != 'e' && S[i - 1] != 'E') return false;
    bool digit = false;
    for (unsigned int k = token_start; k < i - 1; k++)
    {
        const char c = S[k];
        if (c >= '0' && c <= '9') digit = true;
        else if (c != '.' && c != ' ') return false;
    }
    return digit;
}

Expression::Expression(void)
{
    if (Expression::func_operators_initialized != true)
    {   Expression::funcs.push_back("_min");
        Expression::funcs.push_back("_max");
        Expression::funcs.push_back("_exp");
        Expression::funcs.push_back("_log");
        Expression::funcs.push_back("_abs");
        Expression::funcs.push_back("_sgn");
        Expression::funcs.push_back("_sqr");
        Expression::funcs.push_back("_sqt");
        Expression::funcs.push_back("_lpw");
        Expression::funcs.push_back("_pos");
        Expression::funcs.push_back("_hsd");
        Expression::funcs.push_back("_ups");
        Expression::funcs.push_back("_bkw");
        Expression::funcs.push_back("_mon");
        Expression::funcs.push_back("_mbs");
        Expression::funcs.push_back("_ekr");
        Expression::funcs.push_back("_gkr");
        Expression::opts.push_back("+");
        Expression::opts.push_back("-");
        Expression::opts.push_back("*");
        Expression::opts.push_back(";");
        Expression::opts.push_back("/");
        Expression::opts.push_back("^");
        Expression::func_operators_initialized = true;
    }
    CalculationStructure.CalcOrder.clear();
    CalculationStructure.targets.clear();
    CalculationStructure.sources.clear();
    SetKind("undetermined");

}

Expression::Expression(string S)
{
    text = S;
    if (Expression::func_operators_initialized != true)
    {   Expression::funcs.push_back("_min");
        Expression::funcs.push_back("_max");
        Expression::funcs.push_back("_exp");
        Expression::funcs.push_back("_log");
        Expression::funcs.push_back("_abs");
        Expression::funcs.push_back("_sgn");
        Expression::funcs.push_back("_sqr");
        Expression::funcs.push_back("_sqt");
        Expression::funcs.push_back("_lpw");
        Expression::funcs.push_back("_pos");
        Expression::funcs.push_back("_hsd");
        Expression::funcs.push_back("_ups");
        Expression::funcs.push_back("_bkw");
        Expression::funcs.push_back("_mon");
        Expression::funcs.push_back("_mbs");
        Expression::funcs.push_back("_ekr");
        Expression::funcs.push_back("_gkr");
        Expression::opts.push_back("+");
        Expression::opts.push_back("-");
        Expression::opts.push_back("*");
        Expression::opts.push_back(";");
        Expression::opts.push_back("/");
        Expression::opts.push_back("^");
        Expression::func_operators_initialized = true;
    }


	vector<string> out;
	//bool inside_quote = false;
    int last_operator_location = -1;
	if (!aquiutils::parantheses_balance(S))
	{
		_errors.push_back("Parentheses do not match in" + S);
		return;
	}
    if (aquiutils::lookup(Expression::funcs, aquiutils::left(S,4))!=-1 )
	{
        if (aquiutils::corresponding_parenthesis(S,4) == int(S.size()-1))
        {   function = aquiutils::right(aquiutils::left(S,4),3);
            S = aquiutils::right(S, S.size() - 4);
        }
	}
	if (aquiutils::left(S,1) == "(")
	{
		if (aquiutils::corresponding_parenthesis(S,0) == -1 )
		{
			_errors.push_back("Parentheses do not match in" + S);
		}
		else if (aquiutils::corresponding_parenthesis(S,0) == int(S.size()-1))
		{
			aquiutils::remove(S,0);
			aquiutils::remove(S,S.size() - 1);
			//if (opts.contains(S.left(1)))
			//	terms.append(CExpression("0"));
            if (aquiutils::lookup(Expression::funcs, aquiutils::left(S,4))!=-1)
			{
                //function = aquiutils::right(aquiutils::left(S,4),3);
			}

		}
	}
	if (aquiutils::isnumber(S))
	{
		SetKind("constant");
		constant = aquiutils::atof(S);
	}
	else
	{
		if (aquiutils::contains(S,"(") || aquiutils::contains(S,")") || aquiutils::contains(S,"+") || aquiutils::contains(S,"-") || aquiutils::contains(S,"*") || aquiutils::contains(S,"/") || aquiutils::contains(S,"^") || aquiutils::contains(S,";"))
		{
			unsigned int parenthesis_level = 0;
			SetKind("expression");
			for (unsigned int i = 0; i < S.size(); i++)
			{
				if (S.substr(i, 1) == "(")
					parenthesis_level++;

				if (S.substr(i, 1) == ")")
					parenthesis_level--;

				if (parenthesis_level == 0)
					if ((S.substr(i, 1) == "+") || (S.substr(i, 1) == "-") || (S.substr(i, 1) == "*") || (S.substr(i, 1) == "/") || (S.substr(i, 1) == "^") || (S.substr(i, 1) == ";"))
					{
                        // A sign right after the exponent marker of a numeric mantissa
                        // (e.g. the '-' in 1e-12 or 2.5E+3) belongs to the number, not an operator.
                        if ((S[i] == '+' || S[i] == '-') && is_exponent_sign(S, i, last_operator_location + 1))
                            continue;
						operators.push_back(S.substr(i, 1));
						Expression sub_exp = Expression(aquiutils::trim(S.substr(last_operator_location+1, i -1- last_operator_location)));
						if (!sub_exp.text.empty())
						{
                            if (operators.size() > 1)
								sub_exp.sign = operators[operators.size() - 2];
							else
								sub_exp.sign = "+";
							terms.push_back(sub_exp);
						}
						else
						{
							sub_exp = Expression("0");
							sub_exp.sign = "+";
							terms.push_back(sub_exp);
						}
						aquiutils::push_back(_errors,sub_exp._errors);
						last_operator_location = i;
					}
			}


            const string rest = aquiutils::trim(S.substr(last_operator_location+1, S.size() - last_operator_location));
            // Nothing split S at the top level, so the last term is S itself. Parsing it again only
            // terminates if the sub-expression strips something (outer parentheses or a known function).
            // Otherwise, e.g. "f(x)", "(a)(b)" or "2e-x" (whose '-' is taken for an exponent sign),
            // the constructor would recurse on the same text until the stack overflows: report it instead.
            if (operators.empty())
            {
                const bool wrapped = !rest.empty() && rest[0] == '(' && aquiutils::corresponding_parenthesis(rest, 0) == int(rest.size() - 1);
                const bool known_function = rest.size() > 4 && rest[4] == '(' && aquiutils::lookup(Expression::funcs, aquiutils::left(rest, 4)) != -1
                                            && aquiutils::corresponding_parenthesis(rest, 4) == int(rest.size() - 1);
                if (!wrapped && !known_function)
                {
                    _errors.push_back("Cannot interpret '" + S + "': no operator outside the parentheses");
                    SetKind("parameter");
                    parameter = S;
                    location = loc::self;
                    return;
                }
            }
            Expression sub_exp = Expression(rest);
			if (!operators.empty())
				sub_exp.sign = operators[operators.size() - 1];
			else
				sub_exp.sign = "+";
			terms.push_back(sub_exp);
			aquiutils::push_back(_errors,sub_exp._errors);
            Setup_Calculation_Structure();

		}
		else
		{
			SetKind("parameter");
			if (aquiutils::split(S,'.').size()==1)
			{   parameter = S;
                location = loc::self;
			}
			else if (aquiutils::split(S,'.').size()==2)
            {
                if (aquiutils::tolower(aquiutils::split(S,'.')[1]) == "s")
                {
                    parameter = aquiutils::split(S,'.')[0];
                    location = loc::source;
                }
                if (aquiutils::tolower(aquiutils::split(S,'.')[1]) == "e")
                {
                    parameter = aquiutils::split(S,'.')[0];
                    location = loc::destination;
                }
                if (aquiutils::tolower(aquiutils::split(S,'.')[1]) == "v")
                {
                    parameter = aquiutils::split(S,'.')[0];
                    location = loc::average_of_links;
                }
                if (aquiutils::tolower(aquiutils::split(S,'.')[1]) == "t")
                {
                    parameter = aquiutils::split(S,'.')[0];
                    location = loc::sum_of_links;
                }
                if (aquiutils::tolower(aquiutils::split(S,'.')[1]) == "m")
                {
                    parameter = aquiutils::split(S,'.')[0];
                    location = loc::max_of_links;
                }
            }
		}
	}
    if (pce_kind == pce_t::unset)
    {
        qDebug() << "The type of expressions has not been determined!";
    }

}

Expression::Expression(const Expression & S)
{
    operators.clear();
    term_vals.clear();
	terms_calculated.clear();
	_errors.clear();
    terms.clear();
	quan = nullptr;
	operators = S.operators;
	constant = S.constant;
	terms = S.terms;
	sign = S.sign;
	function = S.function;
	parameter = S.parameter;
	SetKind(S.param_constant_expression);
	unit = S.unit;
	text = S.text;
	location = S.location;
    term_sources.clear();
    term_sources_determined = false;
    sourceterms_resized = false;
    CalculationStructure = S.CalculationStructure;

    if (pce_kind == pce_t::unset)
    {
        qDebug() << "The type of expressions has not been determined!";
    }

}

Expression & Expression::operator=(const Expression &S)
{
    if (this == &S)
        return *this; 
	terms.clear();
	term_vals.clear();
	terms_calculated.clear();
	_errors.clear();
	quan = nullptr;
	operators = S.operators;
	constant = S.constant;
	terms = S.terms;
	sign = S.sign;
    function = S.function;
	parameter = S.parameter;
	SetKind(S.param_constant_expression);
	unit = S.unit;
	text = S.text;
    location = S.location;
    term_sources.clear();
    term_sources_determined = false;
    sourceterms_resized = false;
    CalculationStructure = S.CalculationStructure;

    if (pce_kind == pce_t::unset)
    {
        qDebug() << "The type of expressions has not been determined!";
    }
	return *this;
}


Expression::~Expression(void)
{
    _errors.clear();
	terms.clear();
	term_sources.clear();
	term_vals.clear();
	terms_calculated.clear();
}

vector<string> Expression::extract_operators(string s)
{
	vector<string> out;
	//bool inside_quote = false;
	int parenthesis_level = 0;
	for (unsigned int i = 0; i < s.size(); i++)
	{
		if (s.substr(i, 1) == "(")
			parenthesis_level++;

		if (s.substr(i, 1) == ")")
			parenthesis_level--;

		if (parenthesis_level == 0)
			if ((s.substr(i, 1) == "+") || (s.substr(i, 1) == "-") || (s.substr(i, 1) == "*") || (s.substr(i, 1) == "/") || (s.substr(i, 1) == "^")) out.push_back(s.substr(i, 1));


	}

	return out;
}

vector<string> Expression::extract_terms(string s)
{
	bool inside_quote = false;
	for (unsigned int i = 0; i < s.size(); i++)
	{
		if (s.substr(i, 1) == "'")
		{
			inside_quote = !inside_quote;
			aquiutils::remove(s, i);
		}
		if (inside_quote)
			if (s.substr(i, 1) == " ") aquiutils::replace(s, i, 1, "|");

	}
	vector<string> out = aquiutils::split(s,' ');
	for (unsigned int i = 0; i < out.size(); i++)
	{
		aquiutils::replace(out[i],"|", " ");
	}
	return out;
}


void Expression::EstablishSourceStructure()
{
    if (!sourceterms_resized)
    {
        {
            term_sources.resize(terms.size());
            for (unsigned int j=0; j<terms.size(); j++)
                term_sources[j].resize(terms.size());
            terms_source_counter.resize(terms.size());
        }
    }
    sourceterms_resized = true;
}


void Expression::ResetTermsSources()
{

    for (unsigned int i=0; i<term_sources.size(); i++)
    {   for (unsigned int j=0; j<term_sources[i].size(); j++)
            term_sources[i][j] = -1;
        terms_source_counter[i]=0;
    }

}



Expression::pce_t Expression::KindFromString(const string &s)
{
    if (s.empty())            return pce_t::unset;
    if (s == "parameter")     return pce_t::parameter;
    if (s == "expression")    return pce_t::expression;
    if (s == "constant")      return pce_t::constant;
    if (s == "undetermined")  return pce_t::undetermined;
    return pce_t::other;
}

void Expression::SetKind(const string &s)
{
    param_constant_expression = s;
    pce_kind = KindFromString(s);
}

// `sign` carries a full operator ("+", "-", "*", "/", "^", ";") and codegen
// reads it as such, so it stays a string; this just avoids the strlen+compare
// on the negation test, which runs twice per operator per evaluation.
static inline bool sign_is_minus(const string &s)
{
    return s.size() == 1 && s[0] == '-';
}

bool Expression::SetQuanPointers(Object *W)
{
    // Runs once per solve for every expression in the model, so it is the
    // safety net that guarantees pce_kind agrees with the string before the
    // solver starts evaluating terms.
    ResyncKind();
    if (pce_kind == pce_t::parameter)
    {   if (location==Expression::loc::self)
            quan = W->Variable(parameter);
        else if (location!=Expression::loc::average_of_links && location!=Expression::loc::sum_of_links && location!=Expression::loc::max_of_links && W->ObjectType()==object_type::link)
            quan = W->GetConnectedBlock(location)->Variable(parameter);
        else
            quan = nullptr;
        return true;
    }
    else if (pce_kind == pce_t::expression)
    {
        for (unsigned int i=0; i<terms.size(); i++)
        {
	        terms[i].SetQuanPointers(W);
        }
        return true;
    }

    return false;

}

// Cached once: std::getenv() scans the whole environment block and was being
// called on every term evaluation, dominating the solver profile.
static inline bool Expression_termlog_enabled()
{
    static const bool enabled = (std::getenv("OHQ_TERMLOG") != nullptr);
    return enabled;
}

double Expression::calc(Object *W, const timing &tmg, bool limit)
{
	if (!W)
	{
		cout << "Pointer is empty!" << std::endl;
		return 0;
	}



    //EstablishSourceStructure();
    //ResetTermsSources();

	if (function=="ups")
	{
        if (terms.size()!=2)
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","Function 'ups' requires two arguments", 7001);
            return 0;
        }
        else if ((W->GetConnectedBlock(Expression::loc::source)==nullptr) || (W->GetConnectedBlock(Expression::loc::destination)==nullptr))
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","When function 'ups' is used the object must have source and destination", 7002);
            return 0;
        }
        else
        {
            const double flow = terms[0].calc(W,tmg,limit);
            if (flow>0)
            {
                return flow*terms[1].calc(W->GetConnectedBlock(Expression::loc::source),tmg,limit);
            }
            else
            {
                return flow*terms[1].calc(W->GetConnectedBlock(Expression::loc::destination),tmg,limit);
            }
        }
	}

    if (function=="bkw")
    {
        if (terms.size()!=2)
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","Function 'bkw' requiers two arguments", 7001);
            return 0;
        }
        else if ((W->GetConnectedBlock(Expression::loc::source)==nullptr) || (W->GetConnectedBlock(Expression::loc::destination)==nullptr))
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","When function 'bkw' is used the object must have source and destination", 7002);
            return 0;
        }
        else
        {
            const double slope = terms[0].calc(W->GetConnectedBlock(Expression::loc::source),tmg,limit) - terms[0].calc(W->GetConnectedBlock(Expression::loc::destination),tmg,limit);
            if (slope>0)
            {
                return terms[1].calc(W->GetConnectedBlock(Expression::loc::source),tmg,limit);
            }
            else
            {
                return terms[1].calc(W->GetConnectedBlock(Expression::loc::destination),tmg,limit);
            }
        }
    }
    if (function=="ekr")
    {
        if (terms.size()!=2)
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","Function 'ekr' requiers two arguments", 7002);
            return 0;
        }
        if (!W->HasQuantity(terms[0].parameter))
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","Block '"+W->GetName()+ "' has no property " + terms[0].parameter, 7003);
            return 0;
        }
        if (W->Variable(terms[0].parameter)->GetType()!=Quan::_type::prec_timeseries && W->Variable(terms[0].parameter)->GetType()!=Quan::_type::timeseries)
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","In block '"+W->GetName()+ "' property '" + terms[0].parameter + "' must be of type time-series", 7003);
            return 0;
        }
        if (W->Variable(terms[0].parameter)->GetTimeSeries())
            return W->Variable(terms[0].parameter)->GetTimeSeries()->Exponential_Kernel(W->Parent()->GetTime(),terms[1].calc(W,tmg,limit));
        else
            return 0;
    }
    if (function=="gkr")
    {
        if (terms.size()!=3)
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","Function 'gkr' requiers three arguments", 7002);
            return 0;
        }
        if (!W->HasQuantity(terms[0].parameter))
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","Block '"+W->GetName()+ "' has no property " + terms[0].parameter, 7003);
            return 0;
        }
        if (W->Variable(terms[0].parameter)->GetType()!=Quan::_type::prec_timeseries && W->Variable(terms[0].parameter)->GetType()!=Quan::_type::timeseries)
        {
            W->Parent()->errorhandler.Append(W->GetName(),"Expression","calc","In block '"+W->GetName()+ "' property '" + terms[0].parameter + "' must be of type time-series", 7003);
            return 0;
        }
        if (W->Variable(terms[0].parameter)->GetTimeSeries())
            return W->Variable(terms[0].parameter)->GetTimeSeries()->Gaussian_Kernel(W->Parent()->GetTime(),terms[1].calc(W,tmg,limit),terms[2].calc(W,tmg,limit));
        else
            return 0;
    }


	// A function of a pure number, e.g. _sqr(16): the constructor strips "_sqr(" into `function`
	// and the remaining "16" becomes a constant node, so the function must be applied here too.
	if (pce_kind == pce_t::constant)
		return function.empty() ? constant : func(function, constant);
	if (pce_kind == pce_t::parameter)
	{
       double out=0;
       if (Expression_termlog_enabled() && parameter.find("dispersivity") != std::string::npos)
       {
           static int _n = 0;
           if (_n++ < 3)
               std::fprintf(stderr, "TERMLOG-ENTRY parameter='dispersivity' W='%s' type=%d location=%d quan=%p\n",
                            W ? W->GetName().c_str() : "(null)", W ? int(W->ObjectType()) : -1,
                            int(location), (void*)quan);
       }

       if (location == loc::self)
        {
            if (limit && W->ObjectType()==object_type::link)
                out = W->GetLimitedVal(parameter, tmg);   // flows nested in link expressions limited too
            else if (quan!=nullptr && quan->GetParent()==W)
                out = W->GetVal(quan, tmg,limit);
            else
                out = W->GetVal(parameter, tmg,limit);
            if (Expression_termlog_enabled() && parameter.find("dispersivity") != std::string::npos)
            {
                static int _n = 0;
                if (_n++ < 3)
                    std::fprintf(stderr, "TERMLOG parameter='%s' W='%s' (type=%d) quan=%p quanParent=%s out=%.17g\n",
                                 parameter.c_str(), W->GetName().c_str(), int(W->ObjectType()),
                                 (void*)quan,
                                 (quan && quan->GetParent()) ? quan->GetParent()->GetName().c_str() : "(none)",
                                 out);
            }
        }
        else if (location!=loc::average_of_links && location!=loc::sum_of_links && location!=loc::max_of_links)
        {
            if (W->GetConnectedBlock(location)!=nullptr)
            {    if (quan!=nullptr && quan->GetParent()==W->GetConnectedBlock(location))
                    out = W->GetConnectedBlock(location)->GetVal(quan, tmg, limit);
                 else
                    out = W->GetConnectedBlock(location)->GetVal(parameter, tmg, limit);
            }
            else
            {   if (limit && W->ObjectType()==object_type::link)
                    out = W->GetLimitedVal(parameter, tmg);
                else if (quan!=nullptr && quan->GetParent()==W)
                    out = W->GetVal(quan, tmg, limit);
                else
                    out = W->GetVal(parameter, tmg, limit);
            }
        }
        else
       {
            if (W->ObjectType()==object_type::block)
            {
                if (location == loc::sum_of_links)
                    out = dynamic_cast<Block*>(W)->GetSumOverLinks(parameter,tmg);
                else if (location == loc::max_of_links)
                    out = dynamic_cast<Block*>(W)->GetMaxOverLinks(parameter,tmg);
                else
                    out = dynamic_cast<Block*>(W)->GetAvgOverLinks(parameter,tmg);
            }
       }

        if (function.empty())
            return out;
        else if (count_operators(";")==0)
            return func(function, out);
	}
	if (pce_kind == pce_t::expression)
	{
        if (operators.empty())
        {
            CalculationStructure.CalcOrder[0].value = terms[0].calc(W,tmg,false);
        }
        else
        {
            for (unsigned int i=0; i<CalculationStructure.CalcOrder.size(); i++)
            {
                oprt(i, CalculationStructure.CalcOrder[i].operatr,W, tmg,limit);
            }
        }
		if (function.empty())
            return CalculationStructure.CalcOrder[CalculationStructure.CalcOrder.size()-1].value;
		else if (count_operators(";")==0)
            return func(function, CalculationStructure.CalcOrder[CalculationStructure.CalcOrder.size()-1].value);
		else if (count_operators(";")==1)
        {
            vector<double> vals=argument_values(CalculationStructure.CalcOrder.size()-1,W,tmg,limit);
            return func(function, vals[0] , vals[1]);
        }
        else if (count_operators(";")==2)
        {
            vector<double> vals1=argument_values(CalculationStructure.CalcOrder.size()-1,W,tmg,limit);
            vector<double> vals2=argument_values(CalculationStructure.CalcOrder.size()-2,W,tmg,limit);
            return func(function, vals1[0], vals1[1], vals2[0]);
        }
    }

    return 0;
}


double Expression::func(const string &f, const double &val)
{

	if (f == "exp")
		return exp(val);
	if (f == "log")
    {	if (val>0)
            return log(val);
        else
            return -1e12;
    }
	if (f == "abs")
		return fabs(val);
	if (f == "sgn")
		return (val>0?+1:-1);
	if (f == "sqr")
        return sqrt(aquiutils::Pos(val));
    if (f == "sqt")
    {	if (val>0)
            return sqrt(val*val/(fabs(val)+1e-4));
        else
            return -sqrt(val*val/(fabs(val)+1e-4));
    }
    if (f == "pos")
        return (val+fabs(val))/2.0;
    if (f == "hsd")
    {
        if (val>=0) return 1; else return 0;
    }
	return val;
}

double Expression::func(const string &f, const double &val1, const double &val2)
{
	if (f == "min")
		return min(val1, val2);
	if (f == "max")
		return max(val1, val2);
	if (f == "mon")
		return val1 / (val1 + val2);
	if (f == "mbs")
		return abs(val1) / (abs(val1) + val2);
	if (f == "lpw")
		return pow(fabs(val1),1-(1-val2)*val1/(1e-6+val1));
	return val1;
}

double Expression::func(const string &f, const double &cond, const double &val1, const double &val2)
{
	if (f == "ups")
	{
        if (cond>=0)
            return val1;
        else
            return val2;
	}
    else if (f=="bkw")
    {
        if (cond>=0)
            return val1;
        else
            return val2;
    }

	return val1;
}


double Expression::oprt(const string &f, const double &val1, const double &val2) const
{
    if (f == "^")
        return pow(aquiutils::Pos(val1), val2);
    if (f == "+") return
        val1 + val2;
    if (f == "-") return
        val1 + val2;
    if (f == "/") return
        val1 / (val2+1e-23);
    if (f == "*") return
        val1*val2;
	return 0;
}

double Expression::oprt(const string &f, unsigned int i1, unsigned int i2, Object *W, const Expression::timing &tmg, bool limit)
{

    for (unsigned int j = 0; j < terms_source_counter[i1]; j++)
    {
        if (term_sources.size() > i2)
            for (unsigned int k=0; k<terms_source_counter[i2]; k++)
            {   if (term_sources[i2][k]!=-1 && term_sources[i1][j]!=-1)
                {   vector<int> vec = term_sources[term_sources[i2][k]];
                    if (aquiutils::lookup(vec,term_sources[i1][j])==-1)
                    {   term_sources[term_sources[i2][k]][terms_source_counter[term_sources[i2][k]]]=term_sources[i1][j];
                        terms_source_counter[term_sources[i2][k]]++;
                    }
                }
            }

    }
    if (term_sources.size() > i2)
        for (unsigned int j = 0; j < terms_source_counter[i2]; j++)
        {
            for (unsigned int k = 0; k<terms_source_counter[i1]; k++)
            {
                if (term_sources[i1][k]!=-1 && term_sources[i2][j]!=-1)
                {
                    if (aquiutils::lookup(term_sources[term_sources[i1][k]],term_sources[i2][j])==-1)
                    {
                        term_sources[term_sources[i1][k]][terms_source_counter[term_sources[i1][k]]] = term_sources[i2][j];
                        terms_source_counter[term_sources[i1][k]]++;
                    }
                }
            }

        }



    double val1;
	double val2;
	if (terms_calculated[i1]) val1 = term_vals[i1]; else val1 = terms[i1].calc(W, tmg, limit);
	if (!(i1>0 && terms_calculated[i1]))
        if (terms[i1].sign == "/")
            val1 = 1/(val1+1e-23);
	if (sign_is_minus(terms[i1].sign)) val1 = -val1;
    if (term_sources.size() > i2)
		if (terms_calculated[i2]) val2 = term_vals[i2]; else
		{
			val2 = terms[i2].calc(W, tmg, limit);
			if (terms[i2].sign == "/") val2 = 1 / (val2+1e-23);
			if (sign_is_minus(terms[i2].sign)) val2 = -val2;
		}
	else
	{
		val1 = 0;
		val2 = val1;
	}

	if (unit == "")
	{
		if (terms[i1].unit != "") unit = terms[i1].unit;
		else if (terms[i2].unit != "") unit = terms[i2].unit;
	}

    for (unsigned int j = 0; j<terms_source_counter[i1]; j++)
    {
        if (f=="^" && sign_is_minus(terms[i1].sign))
            term_vals[term_sources[i1][j]] = -oprt(f, -val1, val2);
        else
            term_vals[term_sources[i1][j]] = oprt(f, val1, val2);
    }
    terms_calculated[i1] = true;
    terms_calculated[i2] = true;
    const int i=term_sources[i1][0];
    return term_vals[i];

}

vector<double> Expression::argument_values(unsigned int calculation_sequence, Object *W, const Expression::timing &tmg, bool limit)
{
    vector<double> out(2);
    const int i1 = CalculationStructure.sources[static_cast<std::vector<int, std::allocator<int>>::size_type>(calculation_sequence) * 2];
    const int i2 = CalculationStructure.sources[static_cast<std::vector<int, std::allocator<int>>::size_type>(calculation_sequence) * 2 + 1];
    double val1=0;
    double val2=0;
    // An argument is either a single term (index >= 0) or the result of an earlier
    // calculation step (index < 0). Signs of single terms are applied as in oprt().
    const int op0 = CalculationStructure.CalcOrder[calculation_sequence].operands[0];
    const int op1 = CalculationStructure.CalcOrder[calculation_sequence].operands[1];
    if (i1>=0)
    {
        val1 = terms[op0].calc(W,tmg,limit);
        if (sign_is_minus(terms[op0].sign)) val1 = -val1;
    }
    else
        val1 = CalculationStructure.CalcOrder[-i1-1000].value;
    if (i2>=0)
    {
        val2 = terms[op1].calc(W,tmg,limit);
        if (sign_is_minus(terms[op1].sign)) val2 = -val2;
    }
    else
        val2 = CalculationStructure.CalcOrder[-i2-1000].value;
    out[0]=val1;
    out[1]=val2;
    return out;
}


double Expression::oprt(unsigned int calculation_sequence, string &f, Object *W, const Expression::timing &tmg, bool limit)
{

    int i1 = CalculationStructure.sources[static_cast<std::vector<int, std::allocator<int>>::size_type>(calculation_sequence) * 2];
    int i2 = CalculationStructure.sources[static_cast<std::vector<int, std::allocator<int>>::size_type>(calculation_sequence) * 2 + 1];
    double val1=0;
    double val2=0;
    if (i1>=0 && i2>=0)
    {
        val1 = terms[CalculationStructure.CalcOrder[calculation_sequence].operands[0]].calc(W,tmg,limit);
        val2 = terms[CalculationStructure.CalcOrder[calculation_sequence].operands[1]].calc(W,tmg,limit);
        if (sign_is_minus(terms[CalculationStructure.CalcOrder[calculation_sequence].operands[0]].sign))
            val1 = -val1;
        if (sign_is_minus(terms[CalculationStructure.CalcOrder[calculation_sequence].operands[1]].sign))
            val2 = -val2;
    }
    else if (i1<0 && i2>=0)
    {
        val1 = CalculationStructure.CalcOrder[-i1-1000].value;
        val2 = terms[CalculationStructure.CalcOrder[calculation_sequence].operands[1]].calc(W,tmg,limit);
        if (sign_is_minus(terms[CalculationStructure.CalcOrder[calculation_sequence].operands[1]].sign))
            val2 = -val2;

    }
    else if (i2<0 && i1>=0)
    {
        val2 = CalculationStructure.CalcOrder[-i2-1000].value;
        val1 = terms[CalculationStructure.CalcOrder[calculation_sequence].operands[0]].calc(W,tmg,limit);
        if (sign_is_minus(terms[CalculationStructure.CalcOrder[calculation_sequence].operands[0]].sign))
            val1 = -val1;

    }
    else if (i2<0 && i1<0)
    {
        val2 = CalculationStructure.CalcOrder[-i2-1000].value;
        val1 = CalculationStructure.CalcOrder[-i1-1000].value;
    }



    //if (terms[CalculationStructure.CalcOrder[calculation_sequence].operands[1]].sign == "/") val2 = 1 / (val2+1e-23);
    //if (terms[CalculationStructure.CalcOrder[calculation_sequence].operands[1]].sign == "-") val2 = -val2;

    if (f=="^" && sign_is_minus(terms[i1].sign))
        CalculationStructure.CalcOrder[calculation_sequence].value = -oprt(f, -val1, val2);
    else
        CalculationStructure.CalcOrder[calculation_sequence].value = oprt(f, val1, val2);



    //qDebug()<<CalculationStructure.CalcOrder[calculation_sequence].value;

    return CalculationStructure.CalcOrder[calculation_sequence].value;

}

int Expression::lookup_operators(const string &s) const
{
    for (unsigned int i=0; i<operators.size(); i++)
        if (operators[i]==s)
            return i;
    return -1;

}

int Expression::count_operators(const string &s) const
{
    int count = 0;
    for (unsigned int i=0; i<operators.size(); i++)
    {
	    if (operators[i]==s)
		    count ++;
    }
    return count;

}

vector<string> Expression::GetAllRequieredStartingBlockProperties()
{
    vector<string> s;
    if (pce_kind == pce_t::parameter)
    {
        if (location == loc::source)
            s.push_back(parameter);
        return s;
    }
    if (pce_kind == pce_t::expression)
    {
        for (unsigned int i = 0; i < terms.size(); i++)
        {
            for (unsigned int j = 0; j < terms[i].GetAllRequieredStartingBlockProperties().size(); j++)
                s.push_back(terms[i].GetAllRequieredStartingBlockProperties()[j]);
        }
        return s;
    }
    return s;
}
vector<string> Expression::GetAllRequieredEndingBlockProperties()
{
    vector<string> s;
    if (pce_kind == pce_t::parameter)
    {
        if (location == loc::destination)
            s.push_back(parameter);
        return s;
    }
    if (pce_kind == pce_t::expression)
    {
        for (unsigned int i = 0; i < terms.size(); i++)
        {
            for (unsigned int j = 0; j < terms[i].GetAllRequieredEndingBlockProperties().size(); j++)
                s.push_back(terms[i].GetAllRequieredEndingBlockProperties()[j]);
        }
        return s;
    }
    return s;
}

Expression Expression::ReviseConstituent(const string &constituent_name, const string &quantity)
{
    Expression out = *this;
    if (pce_kind == pce_t::parameter)
    {
        if (parameter==quantity)
        {   out.parameter = constituent_name + ":" + quantity;
            return out;
        }
    }
    for (unsigned int i=0; i<terms.size(); i++)
    {
        if (terms[i].pce_kind == pce_t::parameter)
        {
            if (out.terms[i].parameter == quantity)
            {
                out.terms[i].parameter = constituent_name + ":" + quantity;
            }

        }
        else if (terms[i].terms.size() > 0)
        {
            out.terms[i] = terms[i].ReviseConstituent(constituent_name,quantity);
        }
    }
    return out;
}

Expression Expression::RenameConstituent(const string &old_constituent_name, const string &new_constituent_name, const string &quantity)
{
    Expression out = *this;
    if (pce_kind == pce_t::parameter)
    {
        if (parameter==old_constituent_name + ":" + quantity)
        {   out.parameter = new_constituent_name + ":" + quantity;
            return out;
        }
    }
    for (unsigned int i=0; i<terms.size(); i++)
    {
        if (terms[i].pce_kind == pce_t::parameter)
        {
            if (out.terms[i].parameter == old_constituent_name + ":" + quantity)
            {
                out.terms[i].parameter = new_constituent_name + ":" + quantity;
            }

        }
        else if (!terms[i].terms.empty())
        {
            out.terms[i] = terms[i].RenameConstituent(old_constituent_name,new_constituent_name, quantity);
        }
    }
    return out;
}


bool Expression::RenameQuantity(const string &oldname, const string &newname)
{
    bool out=false;


    if (pce_kind == pce_t::parameter)
    {
        if (parameter==oldname)
        {   parameter = newname;
            return true;
        }
    }
    for (unsigned int i=0; i<terms.size(); i++)
    {

        if (terms[i].pce_kind == pce_t::parameter)
        {
            if (terms[i].parameter == oldname)
            {
                terms[i].parameter = newname;
                out = true;
            }

        }
        else if (terms[i].pce_kind == pce_t::expression)
        {
            if (terms[i].RenameQuantity(oldname,newname))   // no ||: it would skip the remaining terms
                out = true;
        }
    }
    return out;
}

// Renames every reference "oldname:<quantity>" in this expression and all of its
// sub-expressions to "newname:<quantity>". Used when a constituent or reaction
// parameter is renamed: copies of its quantities refer to the constituent's own
// properties (e.g. "Tracer:dispersivity") that are not stored on the object
// holding the copy, so renaming by full quantity name alone misses them.
bool Expression::RenameConstituentPrefix(const string &oldname, const string &newname)
{
    bool out = false;
    const string oldprefix = oldname + ":";
    if (pce_kind == pce_t::parameter && parameter.compare(0, oldprefix.size(), oldprefix) == 0)
    {
        parameter = newname + ":" + parameter.substr(oldprefix.size());
        out = true;
    }
    for (unsigned int i = 0; i < terms.size(); i++)
        if (terms[i].RenameConstituentPrefix(oldname, newname))
            out = true;
    return out;
}

string Expression::ToString() const
{
    string out;
    if (pce_kind == pce_t::parameter)
    {
        out += parameter;
        if (location == loc::source)
            out+=".s";
        if (location == loc::destination)
            out+=".e";
        if (location == loc::average_of_links)
            out+=".v";
        if (location == loc::sum_of_links)
            out+=".t";
        if (location == loc::max_of_links)
            out+=".m";
        return out;
    }
    if (pce_kind == pce_t::constant)
    {
        if (function.empty())
            return aquiutils::numbertostring(constant);
        return "_" + function + "(" + aquiutils::numbertostring(constant) + ")";
    }
    if (!function.empty()) out += "_" + function;
    out += "(";
    for (unsigned int i=0; i<terms.size();i++)
    {
        out += terms[i].ToString();
        if (i<terms.size()-1) out += operators[i];
    }
    out += ")";
    return out;
}

void Expression::Setup_Calculation_Structure(){


    CalculationStructure.CalcOrder.clear();
    CalculationStructure.targets.clear();
    CalculationStructure.sources.clear();
    for (int i = operators.size() - 1; i >= 0; i--)
    {
        if (operators[i] == "^")
            AppendTermToStructure(i);


    }
    for (int i = 0; i <operators.size(); i++)
    {
        if (operators[i] == "/")
        {
            AppendTermToStructure(i);
        }
    }

    for (int i = operators.size() - 1; i >= 0; i--)
    {
        if (operators[i] == "*")
        {
            AppendTermToStructure(i);
        }
    }

    for (int i = operators.size() - 1; i >= 0; i--)
    {
        if (operators[i] == "+")
        {
            AppendTermToStructure(i);
        }
    }

    for (int i = operators.size() - 1; i >= 0; i--)
    {
        if (operators[i] == "-")
        {
            AppendTermToStructure(i);
        }
    }
    for (int i = operators.size() - 1; i >= 0; i--)
    {
        if (operators[i] == ";")
        {
            AppendTermToStructure(i);
        }
    }
    if (operators.empty())
    {
        _calculation_pattern pattern;
        pattern.operands.push_back(0);
        pattern.output_cell_id = 0;
        CalculationStructure.CalcOrder.push_back(pattern);
        CalculationStructure.sources.push_back(0);
        CalculationStructure.targets.push_back(0);
    }

}

int Expression::find_order_of_source_container(int j)
{
    if (j>=0)
    {   if (aquiutils::lookup(CalculationStructure.sources,j,true)==-1)
            return -1;
        const int i = CalculationStructure.targets[aquiutils::lookup(CalculationStructure.sources,j,true)];
        if (aquiutils::lookup(CalculationStructure.sources,-i-1000)!=-1)
        {
            return find_order_of_source_container(-i-1000);
        }
        return CalculationStructure.targets[j];
    }
    else
    {
        if (aquiutils::lookup(CalculationStructure.sources,j,true))
        {
            if (aquiutils::lookup(CalculationStructure.sources,j,true)==-1)
                return -j-1000;
            if (CalculationStructure.targets[aquiutils::lookup(CalculationStructure.sources,j,true)]==-j-1000)
                return -j-1000;
            else
                return find_order_of_source_container(-CalculationStructure.targets[aquiutils::lookup(CalculationStructure.sources,j,true)]-1000);
        }
    }
    return -1;
}

int Expression::get_target_item_of_term(int term_id)
{
    int out;
    if (aquiutils::lookup(CalculationStructure.sources,term_id,true)==-1)
        return -1;
    else
    {    out = CalculationStructure.targets[aquiutils::lookup(CalculationStructure.sources,term_id,true)];
        if (get_target_item_of_term(-1000-out)!=-1)
            out = get_target_item_of_term(-1000-out);
    }
    return out;
}

void Expression::AppendTermToStructure(int i)
{
    _calculation_pattern pattern;
    pattern.operands.push_back(i);
    pattern.operands.push_back(i+1);
    pattern.operatr = operators[i];
    if (i>0)
        pattern.sign = operators[i-1];
    pattern.output_cell_id = CalculationStructure.CalcOrder.size();
    int order_of_source_container1=-1;
    int order_of_source_container2=-1;
    CalculationStructure.CalcOrder.push_back(pattern);
    if (aquiutils::lookup(CalculationStructure.sources,i,true)!=-1)
    {
        order_of_source_container1 = get_target_item_of_term(i);
    }

    if (aquiutils::lookup(CalculationStructure.sources,i+1,true)!=-1)
    {
        order_of_source_container2 = get_target_item_of_term(i+1);

    }
    if (order_of_source_container1!=-1)
        CalculationStructure.sources.push_back(-1000-order_of_source_container1);
    else
        CalculationStructure.sources.push_back(i);
    if (order_of_source_container2!=-1)
        CalculationStructure.sources.push_back(-1000-order_of_source_container2);
    else
        CalculationStructure.sources.push_back(i+1);
    CalculationStructure.targets.push_back(pattern.output_cell_id);
    CalculationStructure.targets.push_back(pattern.output_cell_id);
}
